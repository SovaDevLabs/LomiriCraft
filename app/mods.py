"""Fabric and Modrinth integration. Every profile owns a separate mod directory."""

import json
import re
import shutil
import zipfile
from urllib.parse import urlencode

from install import VERSIONS, maven_job
from storage import ROOT, api, batch, check, digest, read, save

MODRINTH = "https://api.modrinth.com/v2/"
FABRIC = "https://meta.fabricmc.net/v2/versions/loader/"
LOADER = "0.20.1"
# Keep the hardware-tested versions together, even when a project ships a
# newer release for the same Minecraft branch. JARs come from Modrinth.
BOOST = {
    "AANobbMI": ("Sodium", "OihdIimA"),
    "gvQqBUqZ": ("Lithium", "iEcXOkz4"),
    "uXXizFIs": ("FerriteCore", "unerR5MN"),
}


def instance(version, loader="fabric"):
    if version not in VERSIONS or loader not in ("vanilla", "fabric"):
        raise ValueError("Недопустимый профиль")
    return ROOT / "instances" / (version + "-" + loader)


def fabric(version, progress):
    if version not in VERSIONS:
        raise ValueError("Неизвестная версия")
    path = ROOT / "fabric" / f"{version}-{LOADER}.json"
    if not path.exists():
        save(path, api(f"{FABRIC}{version}/{LOADER}/profile/json"))
    profile = read(path)
    if (
        profile["inheritsFrom"] != version
        or profile["mainClass"] != "net.fabricmc.loader.impl.launch.knot.KnotClient"
    ):
        raise ValueError("Нет совместимого Fabric Loader")
    jobs = []
    for lib in profile["libraries"]:
        group, artifact, v = lib["name"].split(":")
        rel = f"{group.replace('.', '/')}/{artifact}/{v}/{artifact}-{v}.jar"
        jobs.append(maven_job(rel, "https://maven.fabricmc.net/", lib.get("sha1")))
    batch(jobs, "Fabric Loader " + LOADER, progress)
    return profile["mainClass"], [job[0] for job in jobs]


def search(version, query):
    instance(version)
    facets = [
        ["project_type:mod"],
        ["categories:fabric"],
        ["versions:" + version],
        ["client_side!=unsupported"],
    ]
    result = api(
        MODRINTH
        + "search?"
        + urlencode(
            {"query": query.strip()[:100], "limit": 24, "facets": json.dumps(facets)}
        )
    )
    return [
        {
            "id": hit["project_id"],
            "title": hit["title"],
            "description": hit["description"],
            "author": hit["author"],
            "slug": hit["slug"],
        }
        for hit in result["hits"]
    ]


def identifier(s):
    if not re.fullmatch(r"[a-zA-Z0-9_-]{1,100}", s or ""):
        raise ValueError("Некорректный ID мода")
    return s


def title(record):
    label = record["title"]
    if record["id"] in BOOST:
        name = BOOST[record["id"]][0]
        if name.lower() not in label.lower():
            return f"{name} {label}"
    return label


def resolve(version, project=None):
    instance(version)
    result = {}

    def add(pid, vid=None):
        check()
        if pid in result:
            if vid and result[pid]["version"] != vid:
                raise ValueError("Конфликт версий обязательной зависимости")
            return
        if len(result) >= 40:
            raise ValueError("Слишком много зависимостей")
        if vid:
            item = api(MODRINTH + "version/" + identifier(vid))
        else:
            q = urlencode(
                {"game_versions": json.dumps([version]), "loaders": '["fabric"]'}
            )
            candidates = api(MODRINTH + "project/" + identifier(pid) + "/version?" + q)
            item = next((x for x in candidates if x["version_type"] == "release"), None)
            if not item:
                raise ValueError(f"{pid} • нет стабильного выпуска для {version}")
        actual = identifier(item["project_id"])
        if (
            (pid and pid != actual)
            or (vid and item["id"] != vid)
            or "fabric" not in item["loaders"]
            or version not in item["game_versions"]
        ):
            raise ValueError("Несовместимая зависимость " + actual)
        file = next(
            (
                f
                for f in item["files"]
                if f["primary"] and f["filename"].endswith(".jar")
            ),
            None,
        )
        if not file or not file["url"].startswith("https://cdn.modrinth.com/"):
            raise ValueError("Не найден основной JAR Modrinth")
        sha = file["hashes"]["sha512"]
        if (
            not re.fullmatch(r"[0-9a-f]{128}", sha)
            or not 0 < file["size"] <= 256 * 1024**2
        ):
            raise ValueError("Проверьте размер и контрольную сумму файла")
        record = {
            "id": actual,
            "title": item["name"],
            "version": identifier(item["id"]),
            "file": actual + "-" + identifier(item["id"]) + ".jar",
            "url": file["url"],
            "size": file["size"],
            "sha": sha,
            "requires": [],
            "conflicts": [],
            "enabled": True,
        }
        result[actual] = record
        for dep in item["dependencies"]:
            if dep["dependency_type"] == "required":
                if not dep.get("project_id"):
                    raise ValueError(
                        "Проверьте зависимость вручную: " + str(dep.get("file_name"))
                    )
                record["requires"].append(identifier(dep["project_id"]))
                add(dep["project_id"], dep.get("version_id"))
            if dep["dependency_type"] == "incompatible" and dep.get("project_id"):
                record["conflicts"].append(dep["project_id"])

    if project is None:
        if version != "1.20.1":
            raise ValueError("Набор проверен только на 1.20.1")
        for pid, (_, vid) in BOOST.items():
            add(pid, vid)
    else:
        add(identifier(project))
    validate(result)
    return result


def registry(version):
    return read(instance(version) / "mods.json", {})


def validate(records):
    enabled = {k for k, m in records.items() if m["enabled"]}
    for m in records.values():
        if m["enabled"] and (
            set(m["requires"]) - enabled or enabled.intersection(m["conflicts"])
        ):
            raise ValueError("Проверьте зависимости и конфликты: " + m["title"])


def modpath(version, m):
    file = m["file"]
    if not re.fullmatch("[a-zA-Z0-9_-]+[.]jar", file):
        raise ValueError("Неверное имя файла")
    return instance(version) / "mods" / (file if m["enabled"] else file + ".off")


def install_mods(version, plan, progress):
    records = registry(version)
    for k, m in plan.items():
        if k in records and records[k]["version"] != m["version"]:
            raise ValueError("Уже установлена другая версия: " + records[k]["title"])
    validate({**records, **plan})
    jobs = []
    for m in plan.values():
        jobs.append(
            (
                ROOT / "downloads" / (m["sha"] + ".jar"),
                m["url"],
                m["sha"],
                m["size"],
                "sha512",
            )
        )
    batch(jobs, "Моды Modrinth", progress)
    for path, *_ in jobs:
        with zipfile.ZipFile(path) as jar:
            if "fabric.mod.json" not in jar.namelist():
                raise ValueError("Файл не содержит метаданные Fabric")
    for m, (path, *_) in zip(plan.values(), jobs):
        dst = modpath(version, m)
        dst.parent.mkdir(parents=True, exist_ok=True)
        tmp = dst.with_suffix(".part")
        shutil.copyfile(path, tmp)
        tmp.replace(dst)
        if m["id"] in records and not records[m["id"]]["enabled"]:
            modpath(version, records[m["id"]]).unlink(missing_ok=True)
        records[m["id"]] = m
    save(instance(version) / "mods.json", records)


def change_mod(version, key, remove=False):
    data = registry(version)
    old = data[key]
    src = modpath(version, old)
    if remove:
        del data[key]
    else:
        data[key] = {**old, "enabled": not old["enabled"]}
    validate(data)
    if remove:
        src.unlink(missing_ok=True)
    else:
        if digest(src, "sha512") != old["sha"]:
            raise ValueError("Файл мода изменился")
        src.replace(modpath(version, data[key]))
    save(instance(version) / "mods.json", data)


def verify_mods(version):
    data = registry(version)
    validate(data)
    for m in data.values():
        if m["enabled"] and digest(modpath(version, m), "sha512") != m["sha"]:
            raise ValueError("Файл мода изменился: " + m["title"])
