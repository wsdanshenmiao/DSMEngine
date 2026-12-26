from __future__ import annotations

import hashlib
import json
import os
import shutil
import tempfile
import urllib.request
import uuid
import zipfile
from pathlib import Path

from .common import DsmError, repository_root, safe_remove_tree


DXC_RELEASES = {
    "1.8.2405": {
        "url": (
            "https://github.com/microsoft/DirectXShaderCompiler/releases/"
            "download/v1.8.2405/dxc_2024_05_24.zip"
        ),
        "sha256": "8d2656e9523e7b3b7c41159237d74f89cc98034056f61f568b8841da0449c965",
    }
}

REQUIRED_DXC_FILES = (
    Path("include/dxcapi.h"),
    Path("lib/dxcompiler.lib"),
    Path("bin/dxcompiler.dll"),
    Path("bin/dxil.dll"),
)


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def install_dxc(
    *,
    root_value: str | None = None,
    version: str = "1.8.2405",
    destination_value: str | None = None,
    force: bool = False,
) -> int:
    root = repository_root(root_value)
    release = DXC_RELEASES.get(version)
    if release is None:
        raise DsmError(f"不支持的 DXC 版本: {version}")
    destination = (
        Path(destination_value).expanduser().resolve()
        if destination_value
        else root / "build" / "dependencies" / f"dxc-{version}"
    )
    if not force and all((destination / relative).is_file() for relative in REQUIRED_DXC_FILES):
        print(f"DXC {version} 已就绪: {destination}")
        return 0

    download_root = root / "build" / "downloads"
    dependency_root = root / "build" / "dependencies"
    download_root.mkdir(parents=True, exist_ok=True)
    dependency_root.mkdir(parents=True, exist_ok=True)
    archive = download_root / f"dxc-{version}.zip"
    if force or not archive.is_file():
        partial = archive.with_suffix(archive.suffix + ".part")
        try:
            with urllib.request.urlopen(release["url"]) as response, partial.open("wb") as output:
                shutil.copyfileobj(response, output)
            os.replace(partial, archive)
        finally:
            if partial.exists():
                partial.unlink()

    actual_hash = sha256_file(archive)
    if actual_hash != release["sha256"]:
        raise DsmError(
            "DXC 压缩包校验失败: "
            f"expected={release['sha256']} actual={actual_hash}"
        )

    extract_root = dependency_root / f".dxc-extract-{uuid.uuid4().hex}"
    extract_root.mkdir(parents=True, exist_ok=False)
    try:
        with zipfile.ZipFile(archive) as bundle:
            extract_root_resolved = extract_root.resolve()
            for member in bundle.infolist():
                member_path = (extract_root / member.filename).resolve(strict=False)
                if not member_path.is_relative_to(extract_root_resolved):
                    raise DsmError(f"DXC 压缩包包含越界路径: {member.filename}")
            bundle.extractall(extract_root)
        compiler = next(
            (
                candidate
                for candidate in extract_root.rglob("dxcompiler.dll")
                if candidate.is_file() and candidate.parent.name.lower() == "bin"
            ),
            None,
        )
        if compiler is None:
            raise DsmError("DXC 压缩包中没有 bin/dxcompiler.dll")
        kit_root = compiler.parent.parent
        if destination.exists():
            if not destination.resolve().is_relative_to(dependency_root.resolve()):
                raise DsmError(f"拒绝覆盖 build/dependencies 之外的 DXC 目录: {destination}")
            safe_remove_tree(dependency_root, destination)
        destination.mkdir(parents=True, exist_ok=True)
        for child in kit_root.iterdir():
            target = destination / child.name
            if child.is_dir():
                shutil.copytree(child, target, dirs_exist_ok=True)
            else:
                shutil.copy2(child, target)
        metadata = {
            "version": version,
            "sha256": release["sha256"],
            "source": release["url"],
        }
        (destination / "dxc.json").write_text(
            json.dumps(metadata, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
            newline="\n",
        )
        print(f"DXC {version} 已安装: {destination}")
        return 0
    finally:
        if extract_root.exists():
            shutil.rmtree(extract_root, ignore_errors=True)
