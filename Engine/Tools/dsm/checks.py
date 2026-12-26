from __future__ import annotations

import os
import re
import subprocess
from pathlib import Path

from .common import DsmError, repository_root


SHADER_INCLUDE = re.compile(r'^\s*#include\s+["<]([^">]+)[">]')


def _validate_shader_include(
    include_path: str,
    project_root: Path | None,
    is_engine_shader: bool,
    source_file: Path,
    line_number: int,
    engine_shader_root: Path,
    errors: list[str],
) -> None:
    if include_path.startswith("/EngineShaders/"):
        mount_root = engine_shader_root
        relative = include_path[len("/EngineShaders/") :]
    elif not is_engine_shader and include_path.startswith("/GameShaders/"):
        assert project_root is not None
        mount_root = project_root / "Shaders"
        relative = include_path[len("/GameShaders/") :]
    else:
        expected = (
            "/EngineShaders/"
            if is_engine_shader
            else "/GameShaders/ or /EngineShaders/"
        )
        errors.append(
            f"{source_file}:{line_number}: include must use {expected}, "
            f"actual: {include_path}"
        )
        return
    segments = relative.split("/")
    if not segments or any(segment in {"", ".", ".."} for segment in segments):
        errors.append(
            f"{source_file}:{line_number}: include contains invalid path segment: "
            f"{include_path}"
        )
        return
    candidate = mount_root.joinpath(*segments).resolve(strict=False)
    mount_resolved = mount_root.resolve(strict=False)
    if not candidate.is_relative_to(mount_resolved):
        errors.append(
            f"{source_file}:{line_number}: include escapes virtual mount root: "
            f"{include_path}"
        )
        return
    if not candidate.is_file():
        errors.append(
            f"{source_file}:{line_number}: include file not found: {include_path}"
        )


def _validate_shader_tree(
    shader_root: Path,
    project_root: Path | None,
    is_engine_shader: bool,
    engine_shader_root: Path,
    errors: list[str],
) -> None:
    if not shader_root.is_dir():
        errors.append(f"Shader directory not found: {shader_root}")
        return
    files = sorted(
        path
        for path in shader_root.rglob("*")
        if path.is_file() and path.suffix.lower() in {".hlsl", ".hlsli", ".h"}
    )
    for file in files:
        text = file.read_text(encoding="utf-8", errors="replace")
        for line_number, line in enumerate(text.splitlines(), start=1):
            match = SHADER_INCLUDE.match(line)
            if match:
                _validate_shader_include(
                    match.group(1),
                    project_root,
                    is_engine_shader,
                    file,
                    line_number,
                    engine_shader_root,
                    errors,
                )


def check_shader_includes(root_value: str | None = None) -> int:
    root = repository_root(root_value)
    engine_shader_root = root / "Engine" / "Shaders"
    errors: list[str] = []
    _validate_shader_tree(
        engine_shader_root,
        None,
        True,
        engine_shader_root,
        errors,
    )
    projects_root = root / "Projects"
    if projects_root.is_dir():
        for project_directory in sorted(
            (path for path in projects_root.iterdir() if path.is_dir()),
            key=lambda path: path.name.lower(),
        ):
            _validate_shader_tree(
                project_directory / "Shaders",
                project_directory,
                False,
                engine_shader_root,
                errors,
            )
    if errors:
        for error in errors:
            print(error, file=os.sys.stderr)
        raise DsmError("Shader include validation failed")
    print("Shader include validation passed")
    return 0


def _git(
    root: Path,
    arguments: list[str],
    *,
    input_text: str | None = None,
    binary: bool = False,
) -> subprocess.CompletedProcess:
    command = ["git", "-C", str(root), *arguments]
    completed = subprocess.run(
        command,
        input=input_text,
        capture_output=True,
        text=not binary,
        encoding=None if binary else "utf-8",
        errors=None if binary else "replace",
    )
    if completed.returncode != 0:
        if binary:
            stderr = completed.stderr.decode("utf-8", errors="replace")
        else:
            stderr = completed.stderr.strip()
        raise DsmError(
            f"git {' '.join(arguments)} 失败，退出码 {completed.returncode}"
            + (f": {stderr}" if stderr else "")
        )
    return completed


def _is_lfs_pointer(root: Path, object_id: str, size: int) -> bool:
    if size > 1024:
        return False
    completed = _git(root, ["cat-file", "blob", object_id], binary=True)
    return completed.stdout.startswith(b"version https://git-lfs.github.com/spec/v1")


def check_repository_hygiene(
    *,
    root_value: str | None = None,
    range_value: str | None = None,
    staged: bool = False,
    warning_bytes: int = 50 * 1024 * 1024,
    block_bytes: int = 100 * 1024 * 1024,
) -> int:
    if (not range_value and not staged) or (range_value and staged):
        raise DsmError("必须且只能指定 --staged 或 --range <git-range>")
    if warning_bytes <= 0 or block_bytes <= warning_bytes:
        raise DsmError("阈值必须满足 0 < warning_bytes < block_bytes")
    root = repository_root(root_value)
    candidates: list[tuple[str, str, str]] = []
    object_cache: dict[str, tuple[int, bool]] = {}

    if staged:
        index_output = _git(
            root,
            ["-c", "core.quotePath=false", "ls-files", "--stage"],
        ).stdout
        index_entries: dict[str, tuple[str, str]] = {}
        for line in index_output.splitlines():
            match = re.match(r"^(\d+) ([0-9a-f]+) (\d)\t(.+)$", line)
            if not match:
                raise DsmError(f"无法解析 git ls-files 输出: {line}")
            index_entries[match.group(4)] = (match.group(1), match.group(2))
        changed_output = _git(
            root,
            [
                "-c",
                "core.quotePath=false",
                "diff",
                "--cached",
                "--name-only",
                "--diff-filter=ACMR",
            ],
        ).stdout
        for path in changed_output.splitlines():
            if not path or path not in index_entries:
                continue
            mode, object_id = index_entries[path]
            if mode == "160000":
                continue
            candidates.append((object_id, path, "staged"))
            size = int(_git(root, ["cat-file", "-s", object_id]).stdout.strip())
            is_lfs = size > warning_bytes and _is_lfs_pointer(root, object_id, size)
            object_cache[object_id] = (size, is_lfs)
    else:
        assert range_value is not None
        object_lines = _git(root, ["rev-list", "--objects", range_value]).stdout
        if not object_lines.strip():
            print(f"Repository hygiene passed: range {range_value} 没有新增对象")
            return 0
        batch = _git(
            root,
            ["cat-file", "--batch-check=%(objecttype) %(objectsize) %(objectname) %(rest)"],
            input_text=object_lines,
        ).stdout
        for line in batch.splitlines():
            match = re.match(
                r"^blob\s+(\d+)\s+([0-9a-f]{40,64})(?:\s+(.*))?$",
                line,
            )
            if not match:
                continue
            size = int(match.group(1))
            object_id = match.group(2)
            path = match.group(3) or "(unknown path)"
            is_lfs = size > warning_bytes and _is_lfs_pointer(root, object_id, size)
            object_cache[object_id] = (size, is_lfs)
            candidates.append((object_id, path, f"range {range_value}"))

    warnings = 0
    blocking = 0
    for object_id, path, source in candidates:
        if object_id not in object_cache:
            size = int(_git(root, ["cat-file", "-s", object_id]).stdout.strip())
            is_lfs = size > warning_bytes and _is_lfs_pointer(root, object_id, size)
            object_cache[object_id] = (size, is_lfs)
        size, is_lfs = object_cache[object_id]
        if is_lfs or size <= warning_bytes:
            continue
        mib = size / (1024 * 1024)
        identity = (
            f"{source}: {path} [{object_id[:12]}, {mib:.2f} MiB]"
        )
        if size > block_bytes:
            blocking += 1
            print(
                "ERROR [100 MiB GitHub 阻断阈值] "
                f"{identity}；请移除该文件，确需版本化时使用精确路径的 LFS",
                file=os.sys.stderr,
            )
        else:
            warnings += 1
            print(
                "WARNING [50 MiB GitHub 提醒阈值] "
                f"{identity}；超过 100 MiB 会被 GitHub 拒绝",
                file=os.sys.stderr,
            )
    if blocking:
        print(
            f"Repository hygiene failed: {blocking} 个阻断项，{warnings} 个提醒",
            file=os.sys.stderr,
        )
        return 1
    print(
        f"Repository hygiene passed: {len(candidates)} 个 blob，"
        f"{warnings} 个提醒，0 个阻断项"
    )
    return 0


def install_git_hooks(
    *,
    root_value: str | None = None,
    force: bool = False,
) -> int:
    root = repository_root(root_value)
    hooks_output = _git(root, ["rev-parse", "--git-path", "hooks"]).stdout.strip()
    hooks_directory = Path(hooks_output)
    if not hooks_directory.is_absolute():
        hooks_directory = (root / hooks_directory).resolve()
    hooks_directory.mkdir(parents=True, exist_ok=True)
    marker = "# dsm-engine-generated-hook"
    templates = {
        "pre-commit": """#!/bin/sh
# dsm-engine-generated-hook
set -eu
repo_root=$(git rev-parse --show-toplevel)
if command -v python3 >/dev/null 2>&1; then
    python_cmd=python3
else
    python_cmd=python
fi
exec "$python_cmd" "$repo_root/Engine/Tools/dsm.py" check-repository --staged
""",
        "pre-push": """#!/bin/sh
# dsm-engine-generated-hook
set -eu
cat >/dev/null
repo_root=$(git rev-parse --show-toplevel)
if command -v python3 >/dev/null 2>&1; then
    python_cmd=python3
else
    python_cmd=python
fi
exec "$python_cmd" "$repo_root/Engine/Tools/dsm.py" check-repository --range origin/main..HEAD
""",
    }
    for name in sorted(templates):
        hook = hooks_directory / name
        if hook.is_file():
            existing = hook.read_text(encoding="utf-8", errors="replace")
            if marker not in existing:
                if not force:
                    raise DsmError(
                        "已存在非 DSMEngine 管理的 hook: "
                        f"{hook}；确认后使用 --force"
                    )
                backup = Path(str(hook) + ".pre-dsm-hygiene.bak")
                if not backup.exists():
                    backup.write_bytes(hook.read_bytes())
        hook.write_text(templates[name], encoding="utf-8", newline="\n")
        print(f"已安装 {name}: {hook}")
    return 0
