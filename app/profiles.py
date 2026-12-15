"""Per-version settings and launch plan."""

import os
import subprocess
from pathlib import Path
from string import Template

from auth import CLIENT_ID
from install import allowed, install
from mods import fabric, instance, verify_mods
from performance import ClusterPolicy
from storage import ROOT, check, read, save, write

APP = Path(__file__).resolve().parent
LIMITS = {
    "heap": (768, 4096),
    "height": (360, 1080),
    "fps": (20, 260),
    "distance": (2, 16),
    "simulation": (5, 12),
    "cores": (2, 16),
    "sensitivity": (20, 300),
    "buttons": (70, 135),
    "opacity": (25, 100),
    "stats": (0, 1),
    "fast": (0, 1),
    "pad": (0, 1),
    "mipmaps": (0, 4),
}
CHOICE = ROOT / "selected.json"


def memory():
    values = {}
    for line in Path("/proc/meminfo").read_text().splitlines():
        key, _, value = line.partition(":")
        if key in ("MemTotal", "MemAvailable"):
            values[key] = int(value.split()[0]) // 1024
    return values


def preset(version, mode):
    heavy = version in ("1.21.1", "1.20.6")
    settings = dict(
        heap=1664 if heavy else 1536,
        height=480 if heavy else 540,
        fps=60,
        distance=4 if heavy else 5,
        simulation=5,
        cores=4,
        fast=0,
        mipmaps=2,
        stats=1,
        sensitivity=100,
        buttons=100,
        opacity=78,
        pad=0,
    )
    if mode == "max":
        settings.update(
            height=480, fps=260, distance=4 if heavy else 5, cores=5, mipmaps=1, fast=1
        )
    if mode == "eco":
        settings.update(height=432, fps=30, distance=3, cores=3, mipmaps=1, stats=0)
    return settings


def sanitize(version, settings):
    result = preset(version, "max")
    if isinstance(settings, dict):
        for k, (lo, hi) in LIMITS.items():
            try:
                result[k] = min(hi, max(lo, int(settings.get(k, result[k]))))
            except (TypeError, ValueError, OverflowError):
                continue
    return result


def select(version, loader, settings=None):
    path = instance(version, loader) / "profile.json"
    values = sanitize(version, settings if settings is not None else read(path, {}))
    save(path, values)
    save(CHOICE, [version, loader])
    return values


def options(folder, settings):
    path = folder / "options.txt"
    old = path.read_text().splitlines() if path.exists() else []
    values = dict(
        renderDistance=settings["distance"],
        simulationDistance=settings["simulation"],
        maxFps=settings["fps"],
        graphicsMode=0,
        guiScale=2,
        enableVsync="false",
        mipmapLevels=settings["mipmaps"],
        biomeBlendRadius=0,
        entityShadows="false",
        particles=2 if settings["fast"] else 1,
        renderClouds='"false"',
        ao="false" if settings["fast"] else "true",
        entityDistanceScaling="0.65" if settings["fast"] else "1.0",
    )
    if not old:
        values.update(lang="ru_ru")
    remaining = [s for s in old if s.partition(":")[0] not in values]
    write(
        path,
        (
            "\n".join(remaining + [f"{k}:{v}" for k, v in values.items()]) + "\n"
        ).encode(),
    )


def environment(settings):
    env = os.environ.copy()
    for name in ("height", "buttons", "opacity", "sensitivity", "stats", "pad"):
        key = "LC_RENDER_HEIGHT" if name == "height" else "LC_" + name.upper()
        env[key] = str(settings[name])
    env["ALSOFT_DRIVERS"] = "pulse"
    return env


def prepare(version, loader, progress):
    folder = instance(version, loader)
    folder.mkdir(parents=True, exist_ok=True)
    java, meta, cp = install(version, progress)
    main = meta["mainClass"]
    if loader == "fabric":
        main, jars = fabric(version, progress)
        cp = jars + cp
        verify_mods(version)
    save(
        folder / "installed.json",
        {"version": version, "java": meta["javaVersion"]["majorVersion"]},
    )
    return java, meta, main, cp


def game_args(account, version, folder, meta):
    if not account or not account.valid():
        raise ValueError("Сначала войдите через Microsoft.")
    subs = dict(
        auth_player_name=account.name,
        version_name=version,
        game_directory=str(folder),
        assets_root=str(ROOT / "assets"),
        assets_index_name=meta["assetIndex"]["id"],
        auth_uuid=account.uuid,
        auth_access_token=account.token,
        clientid=CLIENT_ID,
        auth_xuid=account.xuid,
        user_type="msa",
        version_type="release",
        resolution_width="960",
        resolution_height="540",
    )
    args = []
    for part in meta["arguments"]["game"]:
        if isinstance(part, dict):
            if not allowed(part.get("rules"), {"has_custom_resolution": True}):
                continue
            part = part["value"]
        for item in part if isinstance(part, list) else [part]:
            args.append(Template(item).substitute(subs))
    return args


def quote(arg):
    if any(c in str(arg) for c in "\r\n\0"):
        raise ValueError("Некорректный аргумент Java")
    return '"' + str(arg).replace("\\", "\\\\").replace('"', '\\"') + '"'


def jvm_args(settings, cp, folder):
    lib = APP / "liblomiri.so"
    args = [
        "-Xms384m",
        f"-Xmx{settings['heap']}m",
        f"-XX:ActiveProcessorCount={settings['cores']}",
        "-Djava.awt.headless=true",
        "-Dorg.lwjgl.glfw.libname=" + str(lib),
        "-Dorg.lwjgl.opengl.libname=" + str(lib),
        "-Dorg.lwjgl.system.SharedLibraryExtractPath=" + str(folder / "natives"),
        "-Dfile.encoding=UTF-8",
    ]
    if settings["fast"]:
        args.extend(
            [
                "-XX:+UseG1GC",
                "-XX:MaxGCPauseMillis=32",
                "-XX:ParallelGCThreads=3",
                "-XX:ConcGCThreads=1",
                "-XX:CICompilerCount=3",
            ]
        )
    return args + ["-cp", os.pathsep.join(map(str, cp))]


def process(cmd, folder, settings, fds=(), *, diagnostic=False):
    log = folder / ("graphics.log" if diagnostic else "launcher.log")
    if log.exists() and not diagnostic:
        log.replace(folder / "previous.log")
    with log.open("wb") as stream:
        with subprocess.Popen(
            cmd,
            cwd=folder,
            env=environment(settings),
            pass_fds=fds,
            stdout=stream,
            stderr=subprocess.STDOUT,
        ) as child:
            policy = ClusterPolicy(child.pid)
            while child.poll() is None:
                if settings["fast"]:
                    policy.update()
                try:
                    child.wait(timeout=1)
                except subprocess.TimeoutExpired:
                    pass
            if child.returncode:
                if diagnostic:
                    raise RuntimeError(
                        f"Ошибка теста {child.returncode}. См. graphics.log в папке профиля."
                    )
                raise RuntimeError(
                    f"Код выхода {child.returncode}. Подробности в журнале профиля."
                )


def launch(account, version, loader, settings, progress):
    if not account or not account.valid():
        raise ValueError("Сначала войдите через Microsoft.")
    folder = instance(version, loader)
    java, meta, main, cp = prepare(version, loader, progress)
    check()
    available = memory()["MemAvailable"]
    if settings["heap"] > available - 512:
        raise ValueError(
            f"Доступно {available} МБ. Уменьшите память Java или закройте другие программы."
        )
    options(folder, settings)
    args = (
        jvm_args(settings, cp, folder)
        + [main]
        + game_args(account, version, folder, meta)
    )
    progress("Запуск игры", 0, 1)
    # Java 17+ argument file backed by RAM. The token stays out of argv and the filesystem.
    fd = os.memfd_create("lomiricraft")
    try:
        with os.fdopen(fd, "wb", closefd=False) as out:
            out.write(("\n".join(map(quote, args)) + "\n").encode())
            out.seek(0)
        process([str(java), f"@/proc/self/fd/{fd}"], folder, settings, (fd,))
    finally:
        os.close(fd)
