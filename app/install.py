"""Install a verified Mojang client and native GNU/Linux arm64 dependencies."""
from pathlib import Path
import os
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request
import re
from storage import ROOT, HEADERS, api, assets, batch, fetch, mojang, read, save

MANIFEST = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"
MAVEN = "https://repo.maven.apache.org/maven2/"
RUNTIMES = {
    17: ("zulu17.70.201-ca-jre17.0.21.1-linux_aarch64.tar.gz",
         "03489b3d69690141d61ff848f7be81d0ac7ded5e6648b393a588b00c80769efc"),
    21: ("zulu21.54.201-ca-jre21.0.13.1-linux_aarch64.tar.gz",
         "b57818391fb10a7afe5f636fac1bc8644cdd998230bf3d94538456d7e781493b"),
}
VERSIONS = ("1.20.1", "1.21.1", "1.20.6", "1.20.4", "1.19.4", "1.19.2", "1.18.2")


def runtime(major, progress):
    name, sha = RUNTIMES[major]
    dest = ROOT/"runtime"/name.removesuffix(".tar.gz")
    java = dest/"bin/java"
    if java.is_file():
        return java
    progress(f"Java {major} • ARM64", 0, 1)
    archive = fetch(ROOT/"runtime"/name, "https://cdn.azul.com/zulu/bin/"+name, sha, algorithm="sha256")
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        with tarfile.open(archive) as tf:
            tf.extractall(tmp, filter="data")
        extracted = Path(tmp)/dest.name
        subprocess.run([extracted/"bin/java", "-version"], check=True, timeout=30)
        os.replace(extracted, dest)
    archive.unlink()
    return java


def metadata(version):
    if version not in VERSIONS:
        raise ValueError("Версия не поддерживается")
    path = ROOT/"versions"/version/(version+".json")
    if not path.exists():
        manifest = api(MANIFEST)
        descriptor = next(v for v in manifest["versions"] if v["id"] == version)
        fetch(*mojang(path, descriptor))
    return read(path)


def allowed(rules, features=None):
    if rules is None:
        return True
    result = False
    features = features or {}
    for rule in rules:
        target = rule.get("os", {})
        if target.get("name", "linux") != "linux" or target.get("arch", "aarch64") != "aarch64":
            continue
        if not all(features.get(k, False) == v for k, v in rule.get("features", {}).items()):
            continue
        result = rule["action"] == "allow"
    return result


def maven_job(rel, base=MAVEN, sha=None):
    if ".." in rel or rel.startswith("/") or not re.fullmatch(r"[a-zA-Z0-9._+/\-]+", rel):
        raise ValueError("Недопустимый путь библиотеки")
    url = base.rstrip("/")+"/"+rel
    if not sha:
        cache = ROOT/"checksums"/(rel+".json")
        sha = read(cache)
        if not sha:
            with urllib.request.urlopen(urllib.request.Request(url+".sha1", headers=HEADERS), timeout=30) as f:
                sha = f.read(256).decode().split()[0]
            if not re.fullmatch("[0-9a-f]{40}", sha):
                raise ValueError("Ошибка SHA-1 " + rel)
            save(cache, sha)
    return ROOT/"libraries"/rel, url, sha


def libraries(meta):
    seen = set()
    for lib in meta["libraries"]:
        name = lib["name"]
        if not allowed(lib.get("rules")) or ":natives-" in name or "linux-x86" in name:
            continue
        d = lib["downloads"].get("artifact")
        if not d:
            continue
        if name in seen:
            continue
        seen.add(name)
        if name.startswith("org.lwjgl:") and name.endswith(":3.2.2"):
            # Some 3.2.2 modules have no linux-arm64 native jar. Upgrade the
            # whole LWJGL family together (the host and native ABIs must match).
            rel = d["path"].replace("3.2.2","3.3.1")
            yield maven_job(rel)
            if not name.startswith("org.lwjgl:lwjgl-glfw:"):
                yield maven_job(rel.replace(".jar","-natives-linux-arm64.jar"))
            continue
        yield mojang(ROOT/"libraries"/d["path"], d)
        if name.startswith("org.lwjgl:") and not name.startswith("org.lwjgl:lwjgl-glfw:"):
            yield maven_job(d["path"].replace(".jar", "-natives-linux-arm64.jar"))


def install(version, progress, with_assets=True):
    progress("Метаданные Mojang", 0, 1)
    meta = metadata(version)
    java = runtime(meta["javaVersion"]["majorVersion"], progress)
    jobs = list(libraries(meta))
    client = ROOT/"versions"/version/(version+".jar")
    jobs.append(mojang(client, meta["downloads"]["client"]))
    batch(jobs, "Клиент и библиотеки", progress)
    if with_assets:
        assets(meta, progress)
    return java, meta, [j[0] for j in jobs]
