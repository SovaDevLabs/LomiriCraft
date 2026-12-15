"""Small, content-checked download store. No external Python dependencies."""
import concurrent.futures
import hashlib
import http.client
import json
import os
from pathlib import Path
import tempfile
import threading
import time
import urllib.parse
import urllib.request

ROOT = Path(os.environ.get("LOMIRICRAFT_HOME", Path.home()/".local/share/lomiricraft.sovadev"))
ROOT.mkdir(parents=True, exist_ok=True, mode=0o700)
AGENT = "SovaDevLabs/LomiriCraft (https://github.com/SovaDevLabs/LomiriCraft)"
HEADERS = {"User-Agent": AGENT, "Accept-Encoding": "identity"}
local = threading.local()
cancel = threading.Event()


class Cancelled(Exception):
    pass


def check():
    if cancel.is_set():
        raise Cancelled("Операция отменена")


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as f:
        f.write(data)
    os.replace(f.name, path)


def save(path, obj):
    write(path, json.dumps(obj, ensure_ascii=False, indent=2).encode())


def read(path, default=None):
    if not path.exists():
        return default
    return json.loads(path.read_bytes())


def api(url, data=None, headers=None, form=False):
    if not url.startswith("https://"):
        raise ValueError("HTTPS required")
    h = dict(HEADERS, **(headers or {}))
    if data is not None:
        if form:
            data = urllib.parse.urlencode(data).encode()
        else:
            data = json.dumps(data).encode()
            h["Content-Type"] = "application/json"
    with urllib.request.urlopen(urllib.request.Request(url, data, h), timeout=30) as f:
        return json.load(f)


def digest(path, algorithm):
    with path.open("rb") as f:
        return hashlib.file_digest(f, algorithm).hexdigest()


def stream(url, out, limit):
    u = urllib.parse.urlsplit(url)
    if u.scheme != "https" or not u.hostname or u.username:
        raise ValueError("HTTPS required")
    pool = local.pool = getattr(local, "pool", {})
    if u.netloc not in pool:
        pool[u.netloc] = http.client.HTTPSConnection(u.netloc, timeout=40)
    conn = pool[u.netloc]
    try:
        conn.request("GET", u.path + ("?" + u.query if u.query else ""), headers=HEADERS)
        with conn.getresponse() as r:
            if r.status != 200:
                raise OSError(f"{u.hostname} HTTP {r.status} • {u.path.split('/')[-1]}")
            while True:
                check()
                block = r.read(256 * 1024)
                if not block:
                    break
                if out.tell() + len(block) > limit:
                    raise ValueError("Слишком большой файл")
                out.write(block)
    except Exception:
        pool.pop(u.netloc).close()
        raise


def fetch(path, url, checksum, size=None, algorithm="sha1"):
    if not checksum or len(checksum) != hashlib.new(algorithm).digest_size * 2:
        raise ValueError("Нет контрольной суммы")
    if path.is_file() and (size is None or path.stat().st_size == size):
        if digest(path, algorithm) == checksum:
            return path
    path.parent.mkdir(parents=True, exist_ok=True)
    for attempt in range(4):
        check()
        tmp = tempfile.NamedTemporaryFile(dir=path.parent, delete=False)
        try:
            with tmp:
                stream(url, tmp, size if size is not None else 1024**3)
            if digest(Path(tmp.name), algorithm) != checksum:
                raise OSError("Не совпадает контрольная сумма " + path.name)
            os.replace(tmp.name, path)
            return path
        except (OSError, http.client.HTTPException):
            if attempt == 3:
                raise
            time.sleep(2**attempt)
        finally:
            Path(tmp.name).unlink(missing_ok=True)


def batch(jobs, label, progress, workers=6):
    unique = {job[0]: job for job in jobs}
    total = len(unique)
    progress(label, 0, total)
    with concurrent.futures.ThreadPoolExecutor(workers) as executor:
        futures = [executor.submit(fetch, *job) for job in unique.values()]
        try:
            for i, f in enumerate(concurrent.futures.as_completed(futures), 1):
                f.result()
                if i % max(1, total//100) == 0 or i == total:
                    progress(label, i, total)
        finally:
            for f in futures:
                f.cancel()


def mojang(path, descriptor):
    return path, descriptor["url"], descriptor["sha1"], descriptor.get("size")


def assets(meta, progress):
    d = meta["assetIndex"]
    idx = fetch(*mojang(ROOT/"assets/indexes"/(d["id"]+".json"), d))
    jobs = []
    for item in read(idx)["objects"].values():
        key = item["hash"]
        rel = key[:2]+"/"+key
        jobs.append((ROOT/"assets/objects"/rel, "https://resources.download.minecraft.net/"+rel, key, item["size"]))
    batch(jobs, "Звуки и ресурсы", progress, 8)
