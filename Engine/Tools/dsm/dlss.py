from __future__ import annotations

import csv
import datetime as dt
import json
import os
import re
import shutil
import subprocess
import time
from pathlib import Path
from typing import Any

from .common import DsmError, repository_root, resolve_repo_path


MODE_DISPLAY = {
    "taa": "TAA",
    "dlss-quality": "DLSS Quality",
    "dlss-balanced": "DLSS Balanced",
    "dlss-performance": "DLSS Performance",
    "dlss-ultra-performance": "DLSS Ultra Performance",
    "dlaa": "DLAA",
}

ALL_PIPELINES = ("forward", "deferred")
ALL_MODES = (
    "taa",
    "dlss-quality",
    "dlss-balanced",
    "dlss-performance",
    "dlss-ultra-performance",
    "dlaa",
)

REQUIRED_EVENT_PATTERNS = (
    r"^resize_960x540$",
    r"^resize_restore$",
    r"^camera_teleport$",
    r"^camera_restore$",
    r"^fov_change$",
    r"^fov_restore$",
    r"^scene_reload$",
    r"^mode_switch_DLAA_ok$",
    r"^mode_switch_TAA_ok$",
)


def _hidden_process_flags() -> int:
    return getattr(subprocess, "CREATE_NO_WINDOW", 0) if os.name == "nt" else 0


def _log_offsets(directory: Path) -> dict[Path, int]:
    if not directory.is_dir():
        return {}
    return {
        path: path.stat().st_size
        for path in directory.glob("*.log")
        if path.is_file()
    }


def _save_log_delta(before: dict[Path, int], directory: Path, destination: Path) -> None:
    content = ""
    for _ in range(20):
        chunks: list[str] = []
        if directory.is_dir():
            for path in sorted(directory.glob("*.log"), key=lambda value: value.name):
                offset = before.get(path, 0)
                size = path.stat().st_size
                if size <= offset:
                    continue
                with path.open("rb") as stream:
                    stream.seek(offset)
                    chunks.append(stream.read().decode("utf-8", errors="replace"))
        content = "".join(chunks)
        if content:
            break
        time.sleep(0.05)
    if not content:
        logs = sorted(
            (path for path in directory.glob("*.log") if path.is_file()),
            key=lambda path: path.stat().st_mtime,
            reverse=True,
        )
        latest = (
            f"最新日志 {logs[0].name} length={logs[0].stat().st_size} "
            f"before={before.get(logs[0], 0)}"
            if logs
            else "无日志文件"
        )
        content = (
            f"未捕获到引擎日志增量。日志目录：{directory}；"
            f"起始偏移数量：{len(before)}；{latest}\n"
        )
    destination.write_text(content, encoding="utf-8", newline="\n")


def _run_detached_and_wait(command: list[str], cwd: Path) -> int:
    try:
        process = subprocess.Popen(
            command,
            cwd=cwd,
            creationflags=_hidden_process_flags(),
        )
    except OSError as error:
        raise DsmError(f"无法启动 {command[0]}: {error}") from error
    return process.wait()


def _load_json(path: Path) -> Any | None:
    if not path.is_file():
        return None
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return None


def _int_value(summary: dict[str, Any] | None, *keys: str, default: int = 0) -> int:
    value: Any = summary
    for key in keys:
        if not isinstance(value, dict) or key not in value:
            return default
        value = value[key]
    try:
        return int(value)
    except (TypeError, ValueError):
        return default


def _number_value(
    summary: dict[str, Any] | None,
    *keys: str,
) -> float | None:
    value: Any = summary
    for key in keys:
        if not isinstance(value, dict) or key not in value:
            return None
        value = value[key]
    try:
        return float(value)
    except (TypeError, ValueError):
        return None


def _event_names(summary: dict[str, Any]) -> list[str]:
    events = summary.get("events")
    if not isinstance(events, list):
        return []
    return [str(event.get("name", "")) for event in events if isinstance(event, dict)]


def _find_capture_file(
    directory: Path,
    since: float,
    existing: set[Path],
) -> Path | None:
    if not directory.is_dir():
        return None
    candidates = [
        path
        for path in directory.glob("*.ngfx-capture")
        if path.is_file()
        and path.resolve() not in existing
        and path.stat().st_mtime >= since - 5
    ]
    if not candidates:
        return None
    return max(candidates, key=lambda path: path.stat().st_mtime)


def _invoke_capture_with_watchdog(
    executable: Path,
    arguments: list[str],
    capture_directories: list[Path],
    existing: set[Path],
    since: float,
    cwd: Path,
) -> dict[str, Any]:
    process = subprocess.Popen(
        [str(executable), *arguments],
        cwd=cwd,
        creationflags=_hidden_process_flags(),
    )
    deadline = time.monotonic() + 180
    captured: Path | None = None
    last_length = -1
    stable_since: float | None = None
    watchdog_terminated = False
    try:
        while process.poll() is None and time.monotonic() < deadline:
            found: Path | None = None
            for directory in capture_directories:
                candidate = _find_capture_file(directory, since, existing)
                if candidate is not None and (
                    found is None
                    or candidate.stat().st_mtime > found.stat().st_mtime
                ):
                    found = candidate
            if found is not None:
                captured = found
                length = found.stat().st_size
                if length == last_length:
                    if stable_since is None:
                        stable_since = time.monotonic()
                    elif time.monotonic() - stable_since >= 3:
                        break
                else:
                    last_length = length
                    stable_since = None
            time.sleep(0.1)

        if process.poll() is None and captured is not None:
            grace_deadline = time.monotonic() + 15
            while process.poll() is None and time.monotonic() < grace_deadline:
                time.sleep(0.1)
        if process.poll() is None:
            process.kill()
            watchdog_terminated = True
        code = process.wait()
        if watchdog_terminated and captured is not None:
            code = 0
        return {
            "exitCode": code,
            "watchdogTerminated": watchdog_terminated,
            "capture": captured,
        }
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()


def _invoke_captured_process(
    executable: Path,
    arguments: list[str],
    stdout_path: Path,
    stderr_path: Path,
    cwd: Path,
) -> int:
    stdout_path.parent.mkdir(parents=True, exist_ok=True)
    stderr_path.parent.mkdir(parents=True, exist_ok=True)
    with stdout_path.open("wb") as stdout_stream, stderr_path.open("wb") as stderr_stream:
        completed = subprocess.run(
            [str(executable), *arguments],
            cwd=cwd,
            stdout=stdout_stream,
            stderr=stderr_stream,
            check=False,
        )
    return completed.returncode


def _quote_inner_argument(value: str) -> str:
    if re.search(r"\s", value):
        return '"' + value.replace('"', r'\"') + '"'
    return value


def _run_nsight_captures(
    *,
    root: Path,
    project_file: Path,
    runtime_manifest: Path,
    executable: Path,
    pipelines: list[str],
    modes: list[str],
    scene: str,
    resolution: str,
    frames: int,
    warmup: int,
    debug_layer: bool,
    results_directory: Path,
    logs_directory: Path,
    screenshots_directory: Path,
    captures_directory: Path,
    run_directory: Path,
) -> bool:
    nsight_root = Path(
        r"C:\Program Files\NVIDIA Corporation\Nsight Graphics 2026.4.1"
        r"\host\windows-desktop-nomad-x64"
    )
    ngfx = nsight_root / "ngfx.exe"
    ngfx_replay = nsight_root / "ngfx-replay.exe"
    default_capture_dir = (
        Path(os.environ.get("USERPROFILE", str(Path.home())))
        / "Documents"
        / "NVIDIA Nsight Graphics"
        / "GraphicsCaptures"
    )
    if not ngfx.is_file():
        raise DsmError(f"未找到 Nsight Graphics：{ngfx}")

    any_failed = False
    reports: list[dict[str, Any]] = []
    for pipeline in pipelines:
        for mode in modes:
            if mode == "taa":
                continue
            tag = f"capture-{pipeline}-{mode}"
            capture_frame = max(
                2,
                warmup + min(8, max(1, int(frames / 2))),
            )
            arguments = [
                "--project",
                str(project_file),
                "--runtime-manifest",
                str(runtime_manifest),
                f"--resolution={resolution}",
                f"--upscaler={mode}",
                "--dlss-validation=benchmark",
                f"--validation-output={results_directory}",
                f"--validation-tag={tag}",
                "--validation-frames",
                str(max(frames, 12)),
                "--validation-warmup",
                str(warmup),
            ]
            if scene:
                arguments.extend(["--scene", scene])
            if pipeline == "deferred":
                arguments.append("--deferred")
            if debug_layer:
                arguments.append("--debug-layer")
            argument_string = " ".join(
                _quote_inner_argument(argument) for argument in arguments
            )
            existing = {
                path.resolve()
                for path in default_capture_dir.glob("*.ngfx-capture")
                if path.is_file()
            } if default_capture_dir.is_dir() else set()
            capture_start = time.time()
            ngfx_arguments = [
                "--activity=Graphics Capture",
                "--platform",
                "Windows",
                f"--output-dir={captures_directory}",
                f"--exe={executable}",
                f"--dir={root}",
                f"--args={argument_string}",
                "--no-timeout",
                "--frame-count",
                "1",
                "--frame-index",
                str(capture_frame),
            ]
            capture_log = logs_directory / f"{tag}.ngfx.log"
            capture_result = _invoke_capture_with_watchdog(
                ngfx,
                ngfx_arguments,
                [captures_directory, default_capture_dir],
                existing,
                capture_start,
                root,
            )
            capture_log.write_text(
                f"ngfx exit={capture_result['exitCode']} "
                f"watchdogTerminated={capture_result['watchdogTerminated']}\n"
                + "\n".join(ngfx_arguments)
                + "\n",
                encoding="utf-8",
                newline="\n",
            )
            captured: Path | None = capture_result["capture"]
            if captured is None:
                captured = _find_capture_file(
                    captures_directory,
                    capture_start,
                    existing,
                )
            if captured is None:
                captured = _find_capture_file(
                    default_capture_dir,
                    capture_start,
                    existing,
                )
            if captured is None:
                any_failed = True
                reports.append(
                    {
                        "pipeline": pipeline,
                        "mode": mode,
                        "captureFrame": capture_frame,
                        "passed": False,
                        "error": "Nsight 未生成 capture 文件",
                        "log": str(capture_log),
                    }
                )
                continue
            final_capture = captures_directory / f"{tag}.ngfx-capture"
            if captured.resolve() != final_capture.resolve():
                final_capture.parent.mkdir(parents=True, exist_ok=True)
                if final_capture.exists():
                    final_capture.unlink()
                shutil.move(str(captured), str(final_capture))

            metadata_path = captures_directory / f"{tag}.metadata.json"
            functions_path = captures_directory / f"{tag}.functions.json"
            objects_path = captures_directory / f"{tag}.objects.json"
            capture_logs_path = captures_directory / f"{tag}.capture-logs.json"
            screenshot_path = screenshots_directory / f"{tag}.png"
            _invoke_captured_process(
                ngfx_replay,
                ["--metadata", str(final_capture)],
                metadata_path,
                logs_directory / f"{tag}.metadata.err.log",
                root,
            )
            _invoke_captured_process(
                ngfx_replay,
                ["--metadata-functions", str(final_capture)],
                functions_path,
                logs_directory / f"{tag}.functions.err.log",
                root,
            )
            _invoke_captured_process(
                ngfx_replay,
                ["--metadata-objects", str(final_capture)],
                objects_path,
                logs_directory / f"{tag}.objects.err.log",
                root,
            )
            _invoke_captured_process(
                ngfx_replay,
                ["--metadata-logs", str(final_capture)],
                capture_logs_path,
                logs_directory / f"{tag}.capture-logs.err.log",
                root,
            )
            _invoke_captured_process(
                ngfx_replay,
                ["--metadata-screenshot", str(screenshot_path), str(final_capture)],
                logs_directory / f"{tag}.screenshot.log",
                logs_directory / f"{tag}.screenshot.err.log",
                root,
            )
            functions = _load_json(functions_path)
            functions = functions if isinstance(functions, list) else []
            evaluate_count = sum(
                1
                for entry in functions
                if isinstance(entry, dict)
                and entry.get("function_name") == "NVSDK_NGX_D3D12_EvaluateFeature"
            )
            metadata = _load_json(metadata_path)
            metadata = metadata if isinstance(metadata, dict) else None
            if metadata is not None and "process_environment" in metadata:
                metadata.pop("process_environment", None)
                metadata_path.write_text(
                    json.dumps(metadata, ensure_ascii=False, indent=2) + "\n",
                    encoding="utf-8",
                    newline="\n",
                )
            capture_passed = (
                evaluate_count == 1
                and metadata is not None
                and str(metadata.get("captured_frame", "")) == str(capture_frame)
                and screenshot_path.is_file()
                and screenshot_path.stat().st_size > 0
            )
            if not capture_passed:
                any_failed = True
            reports.append(
                {
                    "pipeline": pipeline,
                    "mode": mode,
                    "captureFrame": capture_frame,
                    "passed": capture_passed,
                    "evaluateCount": evaluate_count,
                    "capturedFrame": (
                        str(metadata.get("captured_frame", ""))
                        if metadata is not None
                        else ""
                    ),
                    "resolution": (
                        str(metadata.get("resolution", ""))
                        if metadata is not None
                        else ""
                    ),
                    "capture": str(final_capture),
                    "metadata": str(metadata_path),
                    "functions": str(functions_path),
                    "objects": str(objects_path),
                    "captureLogs": str(capture_logs_path),
                    "screenshot": str(screenshot_path),
                    "log": str(capture_log),
                }
            )
    (run_directory / "capture-summary.json").write_text(
        json.dumps(reports, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    return any_failed


def validate_dlss(args: Any) -> int:
    root = repository_root(args.root)
    if args.frames <= 0 or args.frames > 100000:
        raise DsmError("Frames 必须在 1 到 100000 之间")
    if args.screenshot_frames <= 0 or args.screenshot_frames > 100:
        raise DsmError("ScreenshotFrames 必须在 1 到 100 之间")
    pipelines = list(args.pipeline or ALL_PIPELINES)
    modes = list(args.mode or ALL_MODES)
    if args.nsight_capture and args.mode is None:
        modes = ["dlss-quality"]
    warmup = (
        int(args.warmup)
        if args.warmup is not None
        else (0 if args.scenario == "events" else 60)
    )
    if warmup < 0 or warmup > 10000:
        raise DsmError("Warmup 必须在 0 到 10000 之间")

    project_file = resolve_repo_path(args.project, root)
    project_root = project_file.parent
    configuration = args.configuration
    runtime_manifest = (
        project_root
        / "Binaries"
        / configuration
        / f"{project_file.stem}.runtime.json"
    )
    executable = root / "Engine" / "Binaries" / configuration / "DSMEngine.exe"
    for required in (project_file, runtime_manifest, executable):
        if not required.is_file():
            raise DsmError(f"缺少运行验证产物：{required}")

    timestamp = dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    run_directory = (
        resolve_repo_path(args.output_directory, root)
        if args.output_directory
        else root / ".tmp" / "verification" / "dlss-validation" / f"run-{timestamp}"
    )
    results_directory = run_directory / "results"
    logs_directory = run_directory / "logs"
    screenshots_directory = run_directory / "screenshots"
    captures_directory = run_directory / "captures"
    for directory in (
        run_directory,
        results_directory,
        logs_directory,
        screenshots_directory,
        captures_directory,
    ):
        directory.mkdir(parents=True, exist_ok=True)

    results: list[dict[str, Any]] = []
    any_failed = False
    started_at = dt.datetime.now().astimezone().isoformat()
    engine_log_directory = project_root / "Saved" / "Logs"

    for pipeline in pipelines:
        for mode in modes:
            tag = f"{pipeline}-{mode}-{args.scenario}"
            stdout_path = logs_directory / f"{tag}.log"
            screenshot_path = (
                screenshots_directory / f"{tag}.png" if args.screenshots else None
            )
            command = [
                str(executable),
                "--project",
                str(project_file),
                "--runtime-manifest",
                str(runtime_manifest),
                f"--resolution={args.resolution}",
                f"--upscaler={mode}",
                f"--dlss-validation={args.scenario}",
                f"--validation-output={results_directory}",
                f"--validation-tag={tag}",
                "--validation-frames",
                str(args.frames),
                "--validation-warmup",
                str(warmup),
            ]
            if args.scene:
                command.extend(["--scene", args.scene])
            if pipeline == "deferred":
                command.append("--deferred")
            if args.debug_layer:
                command.append("--debug-layer")
            if not args.vsync:
                command.append("--no-vsync")
            if screenshot_path is not None:
                command.append(f"--validation-screenshot={screenshot_path}")
                command.extend(
                    ["--validation-screenshot-frames", str(args.screenshot_frames)]
                )

            offsets = _log_offsets(engine_log_directory)
            exit_code = _run_detached_and_wait(command, root)
            _save_log_delta(offsets, engine_log_directory, stdout_path)
            summary_path = results_directory / f"{tag}.json"
            summary = _load_json(summary_path)
            summary = summary if isinstance(summary, dict) else None
            expected_mode = MODE_DISPLAY[mode]
            observed_mode = ""
            mode_ok = False
            eval_ok = False
            option_ok = False
            debug_ok = False
            objects_ok = False
            events_ok = args.scenario != "events"
            screenshot_ok = screenshot_path is None
            history_resets = 0
            missing_events: list[str] = []

            if stdout_path.is_file():
                history_resets = stdout_path.read_text(
                    encoding="utf-8", errors="replace"
                ).count("时间历史重置")
            if summary is not None:
                observed_mode = str(
                    summary.get(
                        "initialUpscaler"
                        if args.scenario == "events"
                        else "finalUpscaler",
                        "",
                    )
                )
                mode_ok = observed_mode == expected_mode
                debug_ok = _int_value(summary, "debugLayer", "errorsDelta") == 0
                is_fixture = args.scene == "/Game/Scenes/DlssValidation.dsmscene"
                objects_ok = (
                    not is_fixture
                    or (
                        bool(summary.get("objects", {}).get("moving"))
                        and bool(summary.get("objects", {}).get("transparent"))
                    )
                )
                if args.scenario == "benchmark":
                    if mode == "taa":
                        eval_ok = (
                            _int_value(summary, "dlss", "sampleEvaluations") == 0
                        )
                        option_ok = (
                            _int_value(summary, "dlss", "sessionOptionSets") == 0
                        )
                    else:
                        eval_ok = (
                            _int_value(summary, "dlss", "sampleEvaluations")
                            == args.frames
                            and _int_value(summary, "dlss", "sampleFailures") == 0
                        )
                        max_option_sets = 0 if warmup > 0 else 1
                        option_ok = (
                            _int_value(summary, "dlss", "sampleOptionSets")
                            <= max_option_sets
                            and _int_value(summary, "dlss", "sessionOptionSets") <= 1
                        )
                else:
                    eval_ok = _int_value(summary, "dlss", "sampleFailures") == 0
                    option_ok = True
                    names = _event_names(summary)
                    for pattern in REQUIRED_EVENT_PATTERNS:
                        if not any(re.search(pattern, name) for name in names):
                            missing_events.append(pattern)
                    events_ok = len(missing_events) == 0 and history_resets >= 6
                if screenshot_path is not None:
                    checked_screenshot = screenshot_path
                    if args.screenshot_frames > 1:
                        checked_screenshot = (
                            screenshot_path.parent
                            / f"{screenshot_path.stem}-00{screenshot_path.suffix}"
                        )
                    screenshot_ok = (
                        checked_screenshot.is_file()
                        and checked_screenshot.stat().st_size > 0
                        and bool(summary.get("screenshot", {}).get("success"))
                    )
            passed = (
                exit_code == 0
                and summary is not None
                and mode_ok
                and eval_ok
                and option_ok
                and debug_ok
                and objects_ok
                and events_ok
                and screenshot_ok
            )
            if not passed:
                any_failed = True
            entry = {
                "pipeline": pipeline,
                "mode": mode,
                "scenario": args.scenario,
                "resolution": args.resolution,
                "frames": args.frames,
                "warmup": warmup,
                "exitCode": exit_code,
                "passed": passed,
                "observedMode": observed_mode,
                "p50Ms": _number_value(summary, "frameMs", "p50"),
                "p90Ms": _number_value(summary, "frameMs", "p90"),
                "p99Ms": _number_value(summary, "frameMs", "p99"),
                "maxMs": _number_value(summary, "frameMs", "max"),
                "longFrames": _int_value(summary, "stutters", "over33_3ms")
                if summary is not None
                else None,
                "hitches": _int_value(summary, "stutters", "over2xP50")
                if summary is not None
                else None,
                "dlssEvaluations": _int_value(summary, "dlss", "sampleEvaluations")
                if summary is not None
                else None,
                "dlssOptionSets": _int_value(summary, "dlss", "sampleOptionSets")
                if summary is not None
                else None,
                "dlssVramWarnings": _int_value(
                    summary, "dlss", "sessionVramWarnings"
                )
                if summary is not None
                else None,
                "estimatedVramPeakBytes": _int_value(
                    summary, "dlss", "estimatedVramPeakBytes"
                )
                if summary is not None
                else None,
                "dxgiLocalUsagePeakBytes": _int_value(
                    summary, "memory", "dxgiLocalUsagePeakBytes"
                )
                if summary is not None
                else None,
                "dxgiLocalBudgetBytes": _int_value(
                    summary, "memory", "dxgiLocalBudgetBytes"
                )
                if summary is not None
                else None,
                "processPrivatePeakBytes": _int_value(
                    summary, "memory", "processPrivateBytesPeakBytes"
                )
                if summary is not None
                else None,
                "debugLayerErrors": _int_value(
                    summary, "debugLayer", "errorsAfter"
                )
                if summary is not None
                else None,
                "historyResetLogCount": history_resets,
                "missingEvents": missing_events,
                "screenshot": str(screenshot_path) if screenshot_path else "",
                "summaryPath": str(summary_path),
                "stdoutLog": str(stdout_path),
            }
            results.append(entry)

    summary_path = run_directory / "summary.json"
    summary_csv_path = run_directory / "summary.csv"
    aggregate = {
        "schemaVersion": 1,
        "startedAt": started_at,
        "completedAt": dt.datetime.now().astimezone().isoformat(),
        "configuration": configuration,
        "scene": args.scene,
        "resolution": args.resolution,
        "frames": args.frames,
        "warmup": warmup,
        "scenario": args.scenario,
        "vsync": bool(args.vsync),
        "results": results,
    }
    summary_path.write_text(
        json.dumps(aggregate, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    csv_fields = [
        "pipeline",
        "mode",
        "passed",
        "p50Ms",
        "p90Ms",
        "p99Ms",
        "maxMs",
        "longFrames",
        "hitches",
        "dlssEvaluations",
        "dlssOptionSets",
        "dlssVramWarnings",
        "estimatedVramPeakBytes",
        "dxgiLocalUsagePeakBytes",
        "debugLayerErrors",
    ]
    with summary_csv_path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=csv_fields)
        writer.writeheader()
        for entry in results:
            writer.writerow({field: entry[field] for field in csv_fields})

    if args.nsight_capture:
        if _run_nsight_captures(
            root=root,
            project_file=project_file,
            runtime_manifest=runtime_manifest,
            executable=executable,
            pipelines=pipelines,
            modes=modes,
            scene=args.scene,
            resolution=args.resolution,
            frames=args.frames,
            warmup=warmup,
            debug_layer=args.debug_layer,
            results_directory=results_directory,
            logs_directory=logs_directory,
            screenshots_directory=screenshots_directory,
            captures_directory=captures_directory,
            run_directory=run_directory,
        ):
            any_failed = True

    print(
        f"{'pipeline':<10} {'mode':<24} {'passed':<7} {'p50':>8} "
        f"{'p90':>8} {'p99':>8} {'max':>8}"
    )
    for entry in results:
        p50 = f"{entry['p50Ms']:.3f}" if entry["p50Ms"] is not None else "-"
        p90 = f"{entry['p90Ms']:.3f}" if entry["p90Ms"] is not None else "-"
        p99 = f"{entry['p99Ms']:.3f}" if entry["p99Ms"] is not None else "-"
        maximum = f"{entry['maxMs']:.3f}" if entry["maxMs"] is not None else "-"
        print(
            f"{entry['pipeline']:<10} {entry['mode']:<24} "
            f"{str(entry['passed']):<7} {p50:>8} {p90:>8} {p99:>8} {maximum:>8}"
        )
    print(f"验证输出目录: {run_directory}")
    print(f"汇总 JSON: {summary_path}")
    print(f"汇总 CSV : {summary_csv_path}")
    if args.nsight_capture:
        print(f"Capture 汇总: {run_directory / 'capture-summary.json'}")
    return 1 if any_failed else 0
