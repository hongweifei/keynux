#!/usr/bin/env python3
"""下载并解包 OldBits Hub 官方发行包。

OldBits Hub 是闭源软件，发行包由官方站点发布。Keynux 只负责按官方目录查询
最新版本、校验 SHA-256、解包到 Ports 目录，不修改程序内容。
"""

from __future__ import annotations

import hashlib
import json
import os
import shutil
import sys
import tarfile
import tempfile
import urllib.parse
import urllib.request
from pathlib import Path

CATALOG = "https://oldbits.net/api/v1/catalog"
DEFAULT_PORTS = "/roms/ports"
DEFAULT_GAMES = "/roms/oldbits"
USER_AGENT = "Keynux/0.4 OldBits Hub installer"


def device_id() -> str:
    for path in ("/etc/machine-id", "/var/lib/dbus/machine-id"):
        try:
            value = Path(path).read_text(encoding="utf-8").strip()
        except OSError:
            continue
        if value:
            return "keynux-" + hashlib.sha256(value.encode()).hexdigest()[:20]
    return "keynux-generic"


def catalog(language: str) -> dict:
    query = urllib.parse.urlencode({
        "kind": "web",
        "device_id": device_id(),
        "syslang": "zh-CN",
        "lang": language,
    })
    request = urllib.request.Request(
        CATALOG + "?" + query, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=60) as response:
        return json.load(response)


def download(url: str, destination: Path) -> None:
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=120) as response:
        with destination.open("wb") as output:
            shutil.copyfileobj(response, output, length=1024 * 1024)


def digest(path: Path) -> str:
    value = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            value.update(chunk)
    return value.hexdigest()


def safe_extract(archive: Path, destination: Path) -> None:
    root = destination.resolve()
    with tarfile.open(archive, "r:gz") as bundle:
        for member in bundle.getmembers():
            target = (destination / member.name).resolve()
            if target != root and root not in target.parents:
                raise RuntimeError(f"压缩包包含越界路径：{member.name}")
            if member.issym():
                link = (target.parent / member.linkname).resolve()
                if link != root and root not in link.parents:
                    raise RuntimeError(f"压缩包包含越界链接：{member.name}")
            elif member.islnk():
                link = (destination / member.linkname).resolve()
                if link != root and root not in link.parents:
                    raise RuntimeError(f"压缩包包含越界链接：{member.name}")
        bundle.extractall(destination)


def install(ports: Path, games: Path) -> int:
    games.mkdir(parents=True, exist_ok=True)
    if (ports / "oldbits-hub" / "lbhub").is_file():
        return 0

    ports.mkdir(parents=True, exist_ok=True)
    release = catalog("zh").get("hub")
    if not release:
        release = catalog("en").get("hub")
    if not release:
        raise RuntimeError("OldBits 官方目录没有发布版本")
    url = release.get("url")
    expected = str(release.get("sha256", "")).lower()
    if not url or not expected:
        raise RuntimeError("OldBits 官方目录缺少下载地址或校验值")

    with tempfile.TemporaryDirectory(
            prefix=".oldbits-", dir=ports) as temporary:
        temporary_path = Path(temporary)
        archive = temporary_path / "OldBitsHub.tar.gz"
        print("正在下载 OldBits Hub 官方发行包……", flush=True)
        download(url, archive)
        actual = digest(archive)
        if actual != expected:
            raise RuntimeError(
                f"OldBits Hub 校验失败（期望 {expected}，实际 {actual}）")

        extracted = temporary_path / "extracted"
        extracted.mkdir()
        safe_extract(archive, extracted)
        source = extracted / "oldbits-hub"
        launcher = extracted / "OldBits Hub.sh"
        if not (source / "lbhub").is_file() or not launcher.is_file():
            raise RuntimeError("OldBits Hub 发行包缺少程序或启动脚本")

        if (ports / "oldbits-hub").exists():
            shutil.rmtree(ports / "oldbits-hub")
        shutil.move(str(source), str(ports / "oldbits-hub"))
        shutil.copy2(launcher, ports / "OldBits Hub.sh")
        os.chmod(ports / "OldBits Hub.sh", 0o755)
        os.chmod(ports / "oldbits-hub" / "lbhub", 0o755)
        intro = ports / "oldbits-hub" / "intro" / "lbintro"
        if intro.is_file():
            os.chmod(intro, 0o755)
        print("OldBits Hub 已安装到 " + str(ports), flush=True)
    return 0


def main() -> int:
    ports = Path(sys.argv[1] if len(sys.argv) > 1 else DEFAULT_PORTS)
    games = Path(sys.argv[2] if len(sys.argv) > 2 else DEFAULT_GAMES)
    try:
        return install(ports, games)
    except Exception as error:  # noqa: BLE001 - 命令行安装器需要报告全部失败
        print(f"OldBits Hub 安装失败：{error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
