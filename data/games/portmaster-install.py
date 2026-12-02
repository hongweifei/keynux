#!/usr/bin/env python3
"""下载并解包 PortMaster 官方发行包。

PortMaster 以 MIT 许可发布，安装包由官方 GitHub Releases 提供。Keynux 不在
镜像内预置游戏移植运行库，首次安装或首次启动时再下载。
"""

from __future__ import annotations

import hashlib
import os
import shutil
import sys
import tempfile
import urllib.request
import zipfile
from pathlib import Path

RELEASE_BASE = "https://github.com/PortsMaster/PortMaster-GUI/releases/latest/download/"
ARCHIVE_NAME = "PortMaster.zip"
CHECKSUM_NAME = "PortMaster.zip.md5"
DEFAULT_DEST = "/roms/ports/PortMaster"
USER_AGENT = "Keynux/0.4 PortMaster installer"


def download(url: str, destination: Path) -> None:
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=120) as response:
        with destination.open("wb") as output:
            shutil.copyfileobj(response, output, length=1024 * 1024)


def digest(path: Path) -> str:
    value = hashlib.md5()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            value.update(chunk)
    return value.hexdigest()


def safe_extract(archive: Path, destination: Path) -> None:
    root = destination.resolve()
    with zipfile.ZipFile(archive) as bundle:
        for member in bundle.infolist():
            target = (destination / member.filename).resolve()
            if target != root and root not in target.parents:
                raise RuntimeError(f"压缩包包含越界路径：{member.filename}")
        bundle.extractall(destination)


def install(destination: Path) -> int:
    if (destination / "PortMaster.sh").is_file():
        return 0

    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(
            prefix=".portmaster-", dir=destination.parent) as temporary:
        temporary_path = Path(temporary)
        archive = temporary_path / ARCHIVE_NAME
        checksum = temporary_path / CHECKSUM_NAME
        print("正在下载 PortMaster 官方发行包……", flush=True)
        download(RELEASE_BASE + ARCHIVE_NAME, archive)
        download(RELEASE_BASE + CHECKSUM_NAME, checksum)

        expected = checksum.read_text(encoding="utf-8").split()
        if not expected:
            raise RuntimeError("PortMaster 校验文件为空")
        actual = digest(archive)
        if actual.lower() != expected[0].lower():
            raise RuntimeError(
                f"PortMaster 校验失败（期望 {expected[0]}，实际 {actual}）")

        extracted = temporary_path / "extracted"
        extracted.mkdir()
        safe_extract(archive, extracted)
        source = extracted / "PortMaster"
        if not (source / "PortMaster.sh").is_file():
            raise RuntimeError("PortMaster 发行包缺少 PortMaster.sh")

        if destination.exists():
            shutil.rmtree(destination)
        shutil.move(str(source), str(destination))
        for name in ("PortMaster.sh", "pugwash"):
            path = destination / name
            if path.is_file():
                os.chmod(path, 0o755)
        # 与 PortMaster 自身的 chmod -R +x 保持一致，避免首次启动时运行库
        # 因压缩包未保留执行位而被拒绝。
        for path in destination.rglob("*"):
            if path.is_file():
                os.chmod(path, path.stat().st_mode | 0o111)
        # PortMaster 的 control.txt 在 sudo 存在时用未加引号的 ESUDO 做字符串
        # 判空，bash 会报 "binary operator expected"。补上引号后再启动。
        control = destination / "control.txt"
        if control.is_file():
            text = control.read_text(encoding="utf-8")
            text = text.replace("[ -z $ESUDO ]", '[ -z "$ESUDO" ]')
            control.write_text(text, encoding="utf-8")
        (destination / ".keynux-version").write_text(
            expected[0] + "\n", encoding="utf-8")
        print("PortMaster 已安装到 " + str(destination), flush=True)
    return 0


def main() -> int:
    destination = Path(sys.argv[1] if len(sys.argv) > 1 else DEFAULT_DEST)
    try:
        return install(destination)
    except Exception as error:  # noqa: BLE001 - 命令行安装器需要报告全部失败
        print(f"PortMaster 安装失败：{error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
