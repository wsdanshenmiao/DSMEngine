from __future__ import annotations

import datetime as dt
import json
import os
import re
import shutil
import subprocess
import sys
import uuid
from pathlib import Path
from typing import Any, Callable

from .common import (
    DsmError,
    configuration_directory,
    find_cmake,
    find_host_tool,
    python_executable,
    repository_root,
    resolve_project_path,
    run_checked,
    run_process,
)


SAFE_NAME = re.compile(r"^[A-Za-z0-9_.-]+$")


def _slug(value: str, fallback: str) -> str:
    result = re.sub(r"[^a-z0-9._-]+", "-", value.lower()).strip("-")
    return result or fallback


def _utc_now() -> str:
    return dt.datetime.now(dt.timezone.utc).isoformat(timespec="milliseconds").replace(
        "+00:00", "Z"
    )


def _quote_command(command: list[str]) -> str:
    if os.name == "nt":
        return subprocess.list2cmdline(command)
    import shlex

    return shlex.join(command)


def _format_display_command(command: list[str], display_executable: str) -> str:
    values = [display_executable, *command[1:]]
    return _quote_command(values)


def _validate_repo_name(value: str, label: str) -> None:
    if not SAFE_NAME.fullmatch(value):
        raise DsmError(
            f"{label} 只允许字母、数字、点、下划线和连字符: {value}"
        )


def _resolve_project_in_repo(value: str, root: Path) -> Path:
    candidate = Path(value).expanduser()
    if not candidate.is_absolute():
        candidate = root / candidate
    candidate = candidate.resolve()
    if candidate == root or not candidate.is_relative_to(root):
        raise DsmError(f"ProjectFile 必须位于仓库目录内且不能是仓库根目录: {candidate}")
    if not candidate.is_file():
        raise DsmError(f"项目描述不存在: {candidate}")
    return candidate


def _key_diagnostics(log_paths: list[Path], limit: int = 8) -> list[str]:
    pattern = re.compile(
        r"error|fatal|failed|failure|exception|LNK\d{4}|\bC\d{4}\b",
        re.IGNORECASE,
    )
    diagnostics: list[str] = []
    seen: set[str] = set()
    for path in log_paths:
        if not path.is_file():
            continue
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            trimmed = line.strip()
            if trimmed and pattern.search(trimmed) and trimmed not in seen:
                seen.add(trimmed)
                diagnostics.append(trimmed)
                if len(diagnostics) >= limit:
                    return diagnostics
    for path in log_paths:
        if not path.is_file():
            continue
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        for line in lines[-limit:]:
            trimmed = line.strip()
            if trimmed and trimmed not in seen:
                seen.add(trimmed)
                diagnostics.append(trimmed)
                if len(diagnostics) >= limit:
                    return diagnostics
    return diagnostics


def _find_executable(value: str) -> str | None:
    if Path(value).is_absolute():
        return value if Path(value).is_file() else None
    return shutil.which(value)


def run_verify(
    *,
    gate: str,
    root_value: str | None = None,
    target: str | None = None,
    project_file: str | None = None,
    preset: str = "engine",
    configuration: str = "Debug",
    task: str = "manual",
    output_root: str = ".tmp/verification",
) -> int:
    root = repository_root(root_value)
    launcher = root / "Engine" / "Tools" / "dsm.py"
    if not launcher.is_file():
        launcher = Path(__file__).resolve().parent.parent / "dsm.py"
    python = python_executable()

    gate_label = gate
    command: list[str]
    display_executable: str
    if gate == "docs":
        command = ["git", "-C", str(root), "diff", "--check"]
        display_executable = "git"
    elif gate == "shader-includes":
        command = [python, str(launcher), "check-shader-includes", "--root", str(root)]
        display_executable = "python"
    elif gate == "module-graph":
        command = [python, str(launcher), "verify-module-graph", "--root", str(root)]
        if project_file:
            resolved = _resolve_project_in_repo(project_file, root)
            command.extend(["--project-file", str(resolved)])
        display_executable = "python"
    elif gate == "project-check":
        if not project_file:
            raise DsmError("Gate project-check 需要 --project-file")
        resolved = _resolve_project_in_repo(project_file, root)
        gate_label = f"project-check:{resolved.stem}"
        command = [
            python,
            str(launcher),
            "check",
            str(resolved),
            "--configuration",
            configuration,
        ]
        display_executable = "python"
    elif gate == "project-build":
        if not project_file:
            raise DsmError("Gate project-build 需要 --project-file")
        resolved = _resolve_project_in_repo(project_file, root)
        gate_label = f"project-build:{resolved.stem}:{configuration}"
        command = [
            python,
            str(launcher),
            "build",
            str(resolved),
            "--configuration",
            configuration,
        ]
        display_executable = "python"
    elif gate == "project-validate":
        if not project_file:
            raise DsmError("Gate project-validate 需要 --project-file")
        resolved = _resolve_project_in_repo(project_file, root)
        gate_label = f"project-validate:{resolved.stem}"
        command = [
            python,
            str(launcher),
            "validate",
            str(resolved),
            "--configuration",
            configuration,
        ]
        display_executable = "python"
    elif gate == "cmake-build":
        if not target:
            raise DsmError("Gate cmake-build 需要 --target")
        _validate_repo_name(target, "Target")
        _validate_repo_name(preset, "Preset")
        build_directory = root / "build" / "cmake" / preset
        gate_label = f"cmake-build:{preset}:{target}:{configuration}"
        command = [
            find_cmake(),
            "--build",
            str(build_directory),
            "--config",
            configuration,
            "--target",
            target,
            "--parallel",
        ]
        display_executable = "cmake"
    else:
        raise DsmError(f"未知验证 gate: {gate}")

    candidate_output = Path(output_root).expanduser()
    if not candidate_output.is_absolute():
        candidate_output = root / candidate_output
    output_resolved = candidate_output.resolve(strict=False)
    if output_resolved == root or not output_resolved.is_relative_to(root):
        raise DsmError(
            f"OutputRoot 必须位于仓库目录内且不能是仓库根目录: {output_resolved}"
        )
    run_id = dt.datetime.now().strftime("%Y%m%d-%H%M%S") + "-" + uuid.uuid4().hex[:8]
    run_directory = (
        output_resolved
        / _slug(task, "manual")
        / _slug(gate_label, gate)
        / run_id
    )
    run_directory.mkdir(parents=True, exist_ok=True)
    stdout_log = run_directory / "stdout.log"
    stderr_log = run_directory / "stderr.log"
    status_path = run_directory / "status.raw.json"

    display_command = _format_display_command(command, display_executable)
    started_at = _utc_now()
    started_clock = dt.datetime.now(dt.timezone.utc)
    process_exit_code = 0
    status = "pass"
    script_exit_code = 0
    diagnostics: list[str] = []
    try:
        executable = _find_executable(command[0])
        if executable is None:
            status = "blocked"
            script_exit_code = 2
            process_exit_code = 2
            diagnostics.append(f"未找到命令: {command[0]}")
            stdout_log.write_bytes(b"")
            stderr_log.write_bytes(b"")
        else:
            actual_command = [executable, *command[1:]]
            with stdout_log.open("wb") as stdout_stream, stderr_log.open(
                "wb"
            ) as stderr_stream:
                completed = subprocess.run(
                    actual_command,
                    cwd=root,
                    stdout=stdout_stream,
                    stderr=stderr_stream,
                )
            process_exit_code = completed.returncode
            if process_exit_code != 0:
                status = "fail"
                script_exit_code = 1
                diagnostics = _key_diagnostics([stderr_log, stdout_log])
    except Exception as error:  # noqa: BLE001 - gate 必须把启动异常写入阻塞记录
        status = "blocked"
        script_exit_code = 2
        process_exit_code = 2
        diagnostics.append(str(error))
        stdout_log.touch(exist_ok=True)
        stderr_log.touch(exist_ok=True)

    ended_at = _utc_now()
    elapsed = (dt.datetime.now(dt.timezone.utc) - started_clock).total_seconds()
    status_document = {
        "gate": gate_label,
        "status": status,
        "cwd": str(root),
        "command": display_command,
        "started_at": started_at,
        "ended_at": ended_at,
        "exit_code": process_exit_code,
        "artifacts": [
            stdout_log.relative_to(root).as_posix(),
            stderr_log.relative_to(root).as_posix(),
        ],
        "diagnostics": diagnostics,
    }
    status_path.write_text(
        json.dumps(status_document, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(f"[{status.upper()}] {gate_label} (exit={process_exit_code}, {elapsed:.2f}s)")
    print(f"status: {status_path.relative_to(root).as_posix()}")
    print(f"stdout: {stdout_log.relative_to(root).as_posix()}")
    print(f"stderr: {stderr_log.relative_to(root).as_posix()}")
    if status != "pass" and diagnostics:
        print("diagnostics:")
        for diagnostic in diagnostics:
            print(f"  - {diagnostic}")
    return script_exit_code
