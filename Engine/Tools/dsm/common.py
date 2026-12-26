from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Iterable, Sequence


TOOLS_DIR = Path(__file__).resolve().parent.parent
REPO_ROOT = TOOLS_DIR.parent.parent
CMAKE_MIN_VERSION = (4, 2, 0)
CMAKE_VERSION_PATTERN = re.compile(
    r"^cmake version (\d+)\.(\d+)(?:\.(\d+))?",
    re.MULTILINE,
)


class DsmError(RuntimeError):
    """可直接展示给用户的 CLI 错误。"""


class CommandError(DsmError):
    def __init__(self, message: str, returncode: int):
        super().__init__(f"{message} (exit={returncode})")
        self.returncode = returncode


def repository_root(value: str | os.PathLike[str] | None = None) -> Path:
    root = REPO_ROOT if value is None else Path(value).expanduser().resolve()
    if not root.is_dir():
        raise DsmError(f"仓库根目录不存在或不是目录: {root}")
    return root


def configuration_directory(configuration: str, capture: bool) -> str:
    if configuration not in {"Debug", "Release"}:
        raise DsmError(f"配置只接受 Debug 或 Release: {configuration}")
    return f"{configuration}-Capture" if capture else configuration


def resolve_project_path(
    value: str | None,
    root: Path,
    *,
    required: bool = True,
) -> Path | None:
    if not value or not value.strip():
        if required:
            raise DsmError("该命令需要项目描述文件")
        return None
    candidate = Path(value).expanduser()
    if not candidate.is_absolute():
        cwdCandidate = candidate.resolve()
        candidate = cwdCandidate if cwdCandidate.is_file() else root / candidate
    candidate = candidate.resolve()
    if not candidate.is_file():
        raise DsmError(f"项目描述不存在: {value}")
    if candidate.suffix.lower() != ".dsmproj":
        raise DsmError(f"项目描述必须使用 .dsmproj 扩展名: {value}")
    return candidate


def resolve_repo_path(value: str | os.PathLike[str], root: Path) -> Path:
    candidate = Path(value).expanduser()
    if not candidate.is_absolute():
        candidate = root / candidate
    return candidate.resolve()


def _format_version(version: tuple[int, int, int]) -> str:
    return ".".join(str(part) for part in version)


def _cmake_version(executable: str) -> tuple[int, int, int] | None:
    try:
        completed = subprocess.run(
            [executable, "--version"],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            check=False,
        )
    except OSError:
        return None
    if completed.returncode != 0:
        return None
    match = CMAKE_VERSION_PATTERN.search(completed.stdout)
    if match is None:
        return None
    return (
        int(match.group(1)),
        int(match.group(2)),
        int(match.group(3) or 0),
    )


def find_cmake() -> str:
    program_files = Path(os.environ.get("ProgramFiles", r"C:\Program Files"))
    candidates: list[str] = []
    for edition in ("Community", "Professional", "Enterprise"):
        candidate = (
            program_files
            / "Microsoft Visual Studio"
            / "18"
            / edition
            / "Common7"
            / "IDE"
            / "CommonExtensions"
            / "Microsoft"
            / "CMake"
            / "CMake"
            / "bin"
            / "cmake.exe"
        )
        if candidate.is_file():
            candidates.append(str(candidate))
    executable = shutil.which("cmake")
    if executable and executable not in candidates:
        candidates.append(executable)
    incompatible: list[str] = []
    for candidate in candidates:
        version = _cmake_version(candidate)
        if version is not None and version >= CMAKE_MIN_VERSION:
            return candidate
        if version is not None:
            incompatible.append(f"{candidate} ({_format_version(version)})")
    if incompatible:
        minimum = _format_version(CMAKE_MIN_VERSION)
        raise DsmError(
            f"CMake 版本过低，需要 {minimum}+；当前检测到: {', '.join(incompatible)}"
        )
    if candidates:
        raise DsmError("找到的 cmake 无法正常运行，请检查 CMake 安装")
    raise DsmError("未找到 cmake，请确保 CMake 4.2+ 或 Visual Studio 2026 内置 CMake 可用")


def run_process(
    command: Sequence[str | os.PathLike[str]],
    *,
    cwd: Path = REPO_ROOT,
    env: dict[str, str] | None = None,
) -> int:
    normalized = [os.fspath(part) for part in command]
    try:
        completed = subprocess.run(normalized, cwd=cwd, env=env)
    except FileNotFoundError as error:
        raise DsmError(f"未找到命令: {normalized[0]}") from error
    except OSError as error:
        raise DsmError(f"无法启动命令 {normalized[0]}: {error}") from error
    return completed.returncode


def run_checked(
    command: Sequence[str | os.PathLike[str]],
    message: str,
    *,
    cwd: Path = REPO_ROOT,
    env: dict[str, str] | None = None,
) -> None:
    code = run_process(command, cwd=cwd, env=env)
    if code != 0:
        raise CommandError(message, code)


def host_tool_path(build_dir: Path, configuration: str) -> Path:
    explicit = os.environ.get("DSM_HOST_TOOL")
    if explicit:
        candidate = Path(explicit).expanduser().resolve()
        if not candidate.is_file():
            raise DsmError(f"DSM_HOST_TOOL 不存在或不是文件: {candidate}")
        return candidate
    name = "DSMTool.exe" if os.name == "nt" else "DSMTool"
    return build_dir / "tools" / configuration / name


def _candidate_host_tools(root: Path, configuration: str) -> list[Path]:
    explicit = os.environ.get("DSM_HOST_TOOL")
    if explicit:
        candidate = Path(explicit).expanduser().resolve()
        if not candidate.is_file():
            raise DsmError(f"DSM_HOST_TOOL 不存在或不是文件: {candidate}")
        return [candidate]
    name = "DSMTool.exe" if os.name == "nt" else "DSMTool"
    build_roots = (root / "build" / "cmake", root / "build")
    found: dict[Path, Path] = {}
    for build_root in build_roots:
        if not build_root.is_dir():
            continue
        for directory in build_root.iterdir():
            if not directory.is_dir():
                continue
            candidate = directory / "tools" / configuration / name
            if candidate.is_file():
                found[candidate.resolve()] = candidate
    return sorted(
        found,
        key=lambda path: path.stat().st_mtime,
        reverse=True,
    )


def build_host_tool(
    root: Path,
    configuration: str,
    *,
    build_dir: Path | None = None,
    preset: str | None = None,
) -> Path:
    cmake = find_cmake()
    if build_dir is None:
        selected_preset = preset or "engine"
        run_checked(
            [cmake, "--preset", selected_preset],
            f"CMake 配置失败: {selected_preset}",
            cwd=root,
        )
        build_dir = root / "build" / "cmake" / selected_preset
    run_checked(
        [
            cmake,
            "--build",
            str(build_dir),
            "--config",
            configuration,
            "--target",
            "DSMTool",
            "--parallel",
        ],
        "DSMTool 构建失败",
        cwd=root,
    )
    tool = host_tool_path(build_dir, configuration)
    if not tool.is_file():
        raise DsmError(f"DSMTool 构建后仍不存在: {tool}")
    return tool


def find_host_tool(
    root: Path,
    configuration: str,
    *,
    allow_build: bool = True,
    build_dir: Path | None = None,
    preset: str | None = None,
) -> Path:
    explicit = os.environ.get("DSM_HOST_TOOL")
    if explicit:
        candidate = Path(explicit).expanduser().resolve()
        if not candidate.is_file():
            raise DsmError(f"DSM_HOST_TOOL 不存在或不是文件: {candidate}")
        return candidate
    if build_dir is not None:
        candidate = host_tool_path(build_dir, configuration)
        if candidate.is_file():
            return candidate
        if allow_build:
            return build_host_tool(
                root,
                configuration,
                build_dir=build_dir,
                preset=preset,
            )
        raise DsmError(f"找不到原生 DSMTool: {candidate}")
    candidates = _candidate_host_tools(root, configuration)
    if candidates:
        return candidates[0]
    if allow_build:
        return build_host_tool(root, configuration, preset=preset)
    raise DsmError(
        f"未找到 {configuration} 配置的 DSMTool；"
        "请先构建 DSMTool target 或设置 DSM_HOST_TOOL"
    )


def invoke_host_tool(
    root: Path,
    configuration: str,
    command: str,
    arguments: Iterable[str | os.PathLike[str]],
    *,
    allow_build: bool = True,
    build_dir: Path | None = None,
    preset: str | None = None,
) -> int:
    tool = find_host_tool(
        root,
        configuration,
        allow_build=allow_build,
        build_dir=build_dir,
        preset=preset,
    )
    return run_process([tool, command, *[os.fspath(value) for value in arguments]], cwd=root)


def normalize_forward_args(arguments: Sequence[str] | None) -> list[str]:
    values = list(arguments or [])
    if values and values[0] == "--":
        values = values[1:]
    return values


def safe_remove_tree(root: Path, target: Path) -> None:
    root_resolved = root.resolve()
    target_resolved = target.resolve(strict=False)
    if target_resolved == root_resolved or not target_resolved.is_relative_to(root_resolved):
        raise DsmError(f"拒绝清理越界路径: {target_resolved}")
    if target_resolved.exists():
        shutil.rmtree(target_resolved)


def python_executable() -> str:
    return sys.executable or "python"
