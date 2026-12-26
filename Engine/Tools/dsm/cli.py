from __future__ import annotations

import argparse
import sys
from pathlib import Path
from typing import Sequence

from . import __version__
from .checks import (
    check_repository_hygiene,
    check_shader_includes,
    install_git_hooks,
)
from .common import (
    CommandError,
    DsmError,
    build_host_tool,
    configuration_directory,
    find_cmake,
    find_host_tool,
    normalize_forward_args,
    repository_root,
    resolve_project_path,
    resolve_repo_path,
    run_checked,
    run_process,
)
from .install import install_dxc
from .verify import run_verify, verify_sdk_sample


def _add_configuration_arguments(
    parser: argparse.ArgumentParser,
    *,
    capture: bool = True,
) -> None:
    parser.add_argument(
        "--configuration",
        choices=("Debug", "Release"),
        default="Debug",
        help="构建或运行配置（默认 Debug）",
    )
    if capture:
        parser.add_argument(
            "--capture",
            action="store_true",
            help="使用 *-Capture 目录并关闭 Streamline",
        )


def _configure_project(
    root: Path,
    project: Path,
    capture: bool,
    extra_arguments: Sequence[str],
) -> None:
    cmake = find_cmake()
    command = [
        cmake,
        "--preset",
        "project",
        f"-DDSM_PROJECT_FILE={project}",
        f"-DDSM_ENABLE_STREAMLINE={'OFF' if capture else 'ON'}",
        *extra_arguments,
    ]
    run_checked(command, "CMake 配置失败: project", cwd=root)


def _configure_preset(
    root: Path,
    preset: str,
    extra_arguments: Sequence[str],
) -> None:
    cmake = find_cmake()
    run_checked(
        [cmake, "--preset", preset, *extra_arguments],
        f"CMake 配置失败: {preset}",
        cwd=root,
    )


def _prepare_project_tool(
    root: Path,
    configuration: str,
) -> Path:
    build_dir = root / "build" / "cmake" / "project"
    return build_host_tool(
        root,
        configuration,
        build_dir=build_dir,
    )


def _run_module_graph_gate(
    root: Path,
    project: Path,
    configuration: str,
    config_directory: str,
    *,
    skip_runtime_manifest: bool,
) -> None:
    tool = _prepare_project_tool(root, configuration)
    manifest = root / "build" / "cmake" / "project" / "generated" / "dsm_modules.json"
    command = [
        tool,
        "validate-module-graph",
        "--root",
        str(root),
        "--project-file",
        str(project),
        "--configuration-directory",
        config_directory,
    ]
    if manifest.is_file():
        command.extend(["--manifest", str(manifest)])
    if skip_runtime_manifest:
        command.append("--skip-runtime-manifest")
    code = run_process(command, cwd=root)
    if code != 0:
        raise CommandError("模块图检查失败", code)
    check_shader_includes(str(root))


def _project_context(args: argparse.Namespace) -> tuple[Path, Path, str]:
    root = repository_root(getattr(args, "root", None))
    project = resolve_project_path(args.project, root)
    assert project is not None
    return root, project, configuration_directory(args.configuration, args.capture)


def _project_runtime_paths(
    root: Path,
    project: Path,
    config_directory: str,
) -> tuple[Path, Path, Path]:
    engine_binaries = root / "Engine" / "Binaries" / config_directory
    runtime_host = engine_binaries / "DSMEngine.exe"
    editor_host = engine_binaries / "DSMEditorHost.exe"
    runtime_manifest = (
        project.parent
        / "Binaries"
        / config_directory
        / f"{project.stem}.runtime.json"
    )
    for artifact in (runtime_host, editor_host, runtime_manifest):
        if not artifact.is_file():
            raise DsmError(f"运行产物不存在，请先构建项目: {artifact}")
    return runtime_host, editor_host, runtime_manifest


def _run_runtime_host(
    root: Path,
    project: Path,
    configuration: str,
    capture: bool,
    *,
    validate_only: bool,
    deferred: bool,
    debug_layer: bool,
    scene: str | None,
    forward_arguments: Sequence[str],
) -> int:
    config_directory = configuration_directory(configuration, capture)
    runtime_host, _, runtime_manifest = _project_runtime_paths(
        root,
        project,
        config_directory,
    )
    command = [
        str(runtime_host),
        "--project",
        str(project),
        "--runtime-manifest",
        str(runtime_manifest),
    ]
    if capture:
        command.append("--no-streamline")
    if deferred:
        command.append("--deferred")
    if debug_layer:
        command.append("--debug-layer")
    if scene:
        command.extend(["--scene", scene])
    if validate_only:
        command.append("--validate-runtime")
    command.extend(normalize_forward_args(forward_arguments))
    code = run_process(command, cwd=root)
    if code != 0:
        raise CommandError("Runtime Host 执行失败", code)
    return 0


def _run_editor_host(
    root: Path,
    project: Path,
    configuration: str,
    capture: bool,
    *,
    validate_only: bool,
    headless: bool,
    scene: str | None,
    forward_arguments: Sequence[str],
) -> int:
    config_directory = configuration_directory(configuration, capture)
    _, editor_host, runtime_manifest = _project_runtime_paths(
        root,
        project,
        config_directory,
    )
    command = [
        str(editor_host),
        "--project",
        str(project),
        "--runtime-manifest",
        str(runtime_manifest),
    ]
    if validate_only or headless:
        command.append("--headless")
    if validate_only:
        command.append("--validate-project")
    if scene:
        command.extend(["--scene", scene])
    command.extend(normalize_forward_args(forward_arguments))
    code = run_process(command, cwd=root)
    if code != 0:
        raise CommandError("Editor Host 执行失败", code)
    return 0


def _cmd_configure(args: argparse.Namespace) -> int:
    root = repository_root(args.root)
    extra = [
        *args.cmake_arg,
        *normalize_forward_args(args.unknown),
    ]
    project = resolve_project_path(args.project, root, required=False)
    if project is not None:
        _configure_project(root, project, args.capture, extra)
    else:
        _configure_preset(root, args.preset or "engine", extra)
    return 0


def _cmd_check(args: argparse.Namespace) -> int:
    root, project, config_directory = _project_context(args)
    _configure_project(root, project, args.capture, [])
    _run_module_graph_gate(
        root,
        project,
        args.configuration,
        config_directory,
        skip_runtime_manifest=True,
    )
    print(f"项目检查通过: {project}")
    return 0


def _cmd_build(args: argparse.Namespace) -> int:
    root, project, config_directory = _project_context(args)
    extra = [
        *args.cmake_arg,
        *normalize_forward_args(args.unknown),
    ]
    _configure_project(root, project, args.capture, extra)
    _run_module_graph_gate(
        root,
        project,
        args.configuration,
        config_directory,
        skip_runtime_manifest=True,
    )
    build_preset = (
        "project-debug" if args.configuration == "Debug" else "project-release"
    )
    cmake = find_cmake()
    run_checked(
        [cmake, "--build", "--preset", build_preset],
        f"CMake 构建失败: {build_preset}",
        cwd=root,
    )
    _run_module_graph_gate(
        root,
        project,
        args.configuration,
        config_directory,
        skip_runtime_manifest=False,
    )
    print(f"项目构建完成: {project} ({config_directory})")
    return 0


def _cmd_run(args: argparse.Namespace) -> int:
    root, project, _ = _project_context(args)
    return _run_runtime_host(
        root,
        project,
        args.configuration,
        args.capture,
        validate_only=False,
        deferred=args.deferred,
        debug_layer=args.debug_layer,
        scene=args.scene,
        forward_arguments=args.unknown,
    )


def _cmd_editor(args: argparse.Namespace) -> int:
    root, project, _ = _project_context(args)
    return _run_editor_host(
        root,
        project,
        args.configuration,
        args.capture,
        validate_only=False,
        headless=args.headless,
        scene=args.scene,
        forward_arguments=args.unknown,
    )


def _cmd_validate(args: argparse.Namespace) -> int:
    root, project, config_directory = _project_context(args)
    _configure_project(root, project, args.capture, [])
    _run_module_graph_gate(
        root,
        project,
        args.configuration,
        config_directory,
        skip_runtime_manifest=False,
    )
    _run_runtime_host(
        root,
        project,
        args.configuration,
        args.capture,
        validate_only=True,
        deferred=args.deferred,
        debug_layer=args.debug_layer,
        scene=args.scene,
        forward_arguments=args.unknown,
    )
    _run_editor_host(
        root,
        project,
        args.configuration,
        args.capture,
        validate_only=True,
        headless=True,
        scene=args.scene,
        forward_arguments=args.unknown,
    )
    print(f"项目验证通过: {project}")
    return 0


def _cmd_plugin(args: argparse.Namespace) -> int:
    root = repository_root(args.root)
    config_directory = configuration_directory(args.configuration, args.capture)
    engine_binaries = root / "Engine" / "Binaries" / config_directory
    editor_host = engine_binaries / "DSMEditorHost.exe"
    if not editor_host.is_file():
        raise DsmError(f"DSMEditorHost.exe 不存在: {editor_host}")
    if args.plugin_root:
        plugin_root = resolve_repo_path(args.plugin_root, root)
    else:
        plugin_root = engine_binaries / "EditorPlugins"
    code = run_process(
        [
            editor_host,
            "--headless",
            "--plugin-root",
            plugin_root,
            "--validate-plugin",
            args.plugin_id,
        ],
        cwd=root,
    )
    if code != 0:
        raise CommandError(f"插件验证失败: {args.plugin_id}", code)
    return 0


def _cmd_install_dxc(args: argparse.Namespace) -> int:
    return install_dxc(
        root_value=args.root,
        version=args.version,
        destination_value=args.destination,
        force=args.force,
    )


def _cmd_stage_sdk(args: argparse.Namespace) -> int:
    root = repository_root(args.root)
    tool = find_host_tool(
        root,
        args.configuration,
        allow_build=True,
        preset=args.preset,
    )
    command = [
        tool,
        "stage-sdk",
        "--root",
        str(root),
        "--configuration",
        args.configuration,
    ]
    if args.capture:
        command.append("--capture")
    code = run_process(command, cwd=root)
    return code


def _infer_manifest_build_dir(root: Path, manifest_value: str | None) -> Path | None:
    if not manifest_value:
        return None
    manifest = Path(manifest_value).expanduser()
    if not manifest.is_absolute():
        manifest = root / manifest
    manifest = manifest.resolve(strict=False)
    if manifest.parent.name != "generated":
        return None
    candidate = manifest.parent.parent
    return candidate if (candidate / "CMakeCache.txt").is_file() else None


def _cmd_verify_module_graph(args: argparse.Namespace) -> int:
    root = repository_root(args.root)
    build_dir = (
        resolve_repo_path(args.build_dir, root)
        if args.build_dir
        else _infer_manifest_build_dir(root, args.manifest)
    )
    tool = find_host_tool(
        root,
        args.configuration,
        allow_build=True,
        build_dir=build_dir,
        preset=args.preset,
    )
    command = [tool, "validate-module-graph", "--root", str(root)]
    option_map = (
        ("--manifest", args.manifest),
        ("--project-file", args.project_file),
        ("--runtime-manifest", args.runtime_manifest),
        ("--configuration-directory", args.configuration_directory),
    )
    for option, value in option_map:
        if value:
            command.extend([option, value])
    if args.skip_runtime_manifest:
        command.append("--skip-runtime-manifest")
    if args.json:
        command.append("--json")
    return run_process(command, cwd=root)


def _cmd_verify_sdk_sample(args: argparse.Namespace) -> int:
    return verify_sdk_sample(
        root_value=args.root,
        configuration=args.configuration,
        capture=args.capture,
    )


def _cmd_verify(args: argparse.Namespace) -> int:
    return run_verify(
        gate=args.gate,
        root_value=args.root,
        target=args.target,
        project_file=args.project_file,
        preset=args.preset,
        configuration=args.configuration,
        task=args.task,
        output_root=args.output_root,
    )


def _cmd_check_repository(args: argparse.Namespace) -> int:
    return check_repository_hygiene(
        root_value=args.root,
        range_value=args.range,
        staged=args.staged,
        warning_bytes=args.warning_bytes,
        block_bytes=args.block_bytes,
    )


def _cmd_check_shader(args: argparse.Namespace) -> int:
    return check_shader_includes(args.root)


def _cmd_install_git_hooks(args: argparse.Namespace) -> int:
    return install_git_hooks(root_value=args.root, force=args.force)


def _cmd_validate_dlss(args: argparse.Namespace) -> int:
    from .dlss import validate_dlss

    return validate_dlss(args)


def _add_project_commands(subparsers: argparse._SubParsersAction) -> None:
    configure = subparsers.add_parser(
        "configure",
        help="配置 Engine preset 或项目",
    )
    configure.add_argument("project", nargs="?", help="可选 .dsmproj 路径")
    configure.add_argument("--root", help="仓库根目录（默认自动定位）")
    configure.add_argument("--preset", help="未传项目时使用的 CMake preset")
    _add_configuration_arguments(configure)
    configure.add_argument("--cmake-arg", action="append", default=[])
    configure.set_defaults(handler=_cmd_configure, accepts_unknown=True)

    check = subparsers.add_parser("check", help="配置并检查项目、模块图和 Shader")
    check.add_argument("project", help=".dsmproj 路径")
    check.add_argument("--root", help="仓库根目录（默认自动定位）")
    _add_configuration_arguments(check)
    check.set_defaults(handler=_cmd_check)

    build = subparsers.add_parser("build", help="配置、检查并构建项目")
    build.add_argument("project", help=".dsmproj 路径")
    build.add_argument("--root", help="仓库根目录（默认自动定位）")
    _add_configuration_arguments(build)
    build.add_argument("--cmake-arg", action="append", default=[])
    build.set_defaults(handler=_cmd_build, accepts_unknown=True)

    run = subparsers.add_parser("run", help="启动 Runtime Host")
    run.add_argument("project", help=".dsmproj 路径")
    run.add_argument("--root", help="仓库根目录（默认自动定位）")
    _add_configuration_arguments(run)
    run.add_argument("--scene")
    run.add_argument("--deferred", action="store_true")
    run.add_argument("--debug-layer", action="store_true")
    run.set_defaults(handler=_cmd_run, accepts_unknown=True)

    editor = subparsers.add_parser("editor", help="启动 Editor Host")
    editor.add_argument("project", help=".dsmproj 路径")
    editor.add_argument("--root", help="仓库根目录（默认自动定位）")
    _add_configuration_arguments(editor)
    editor.add_argument("--scene")
    editor.add_argument("--headless", action="store_true")
    editor.set_defaults(handler=_cmd_editor, accepts_unknown=True)

    validate = subparsers.add_parser("validate", help="运行模块检查和双 Host 验证")
    validate.add_argument("project", help=".dsmproj 路径")
    validate.add_argument("--root", help="仓库根目录（默认自动定位）")
    _add_configuration_arguments(validate)
    validate.add_argument("--scene")
    validate.add_argument("--deferred", action="store_true")
    validate.add_argument("--debug-layer", action="store_true")
    validate.add_argument("--headless", action="store_true")
    validate.set_defaults(handler=_cmd_validate, accepts_unknown=True)

    plugin = subparsers.add_parser("plugin", help="让 Editor Host 验证部署插件")
    plugin.add_argument("--plugin-id", required=True)
    plugin.add_argument("--plugin-root")
    plugin.add_argument("--root", help="仓库根目录（默认自动定位）")
    _add_configuration_arguments(plugin)
    plugin.set_defaults(handler=_cmd_plugin)


def _add_tool_commands(subparsers: argparse._SubParsersAction) -> None:
    dxc = subparsers.add_parser("install-dxc", help="下载、校验并安装固定版本 DXC")
    dxc.add_argument("--root", help="仓库根目录")
    dxc.add_argument("--version", default="1.8.2405")
    dxc.add_argument("--destination")
    dxc.add_argument("--force", action="store_true")
    dxc.set_defaults(handler=_cmd_install_dxc)

    sdk = subparsers.add_parser("stage-sdk", help="调用 DSMTool staging SDK")
    sdk.add_argument("--root", help="仓库根目录")
    sdk.add_argument("--preset", help="补建 DSMTool 时使用的 CMake preset")
    _add_configuration_arguments(sdk)
    sdk.set_defaults(handler=_cmd_stage_sdk)

    module_graph = subparsers.add_parser(
        "verify-module-graph",
        help="校验模块图、项目、插件和 runtime manifest",
    )
    module_graph.add_argument("--root")
    module_graph.add_argument("--configuration", choices=("Debug", "Release"), default="Debug")
    module_graph.add_argument("--preset")
    module_graph.add_argument("--build-dir")
    module_graph.add_argument("--manifest")
    module_graph.add_argument("--project-file")
    module_graph.add_argument("--runtime-manifest")
    module_graph.add_argument("--configuration-directory")
    module_graph.add_argument("--skip-runtime-manifest", action="store_true")
    module_graph.add_argument("--json", action="store_true")
    module_graph.set_defaults(handler=_cmd_verify_module_graph)

    sdk_sample = subparsers.add_parser(
        "verify-sdk-sample",
        help="独立构建并加载 staged SDK 样例插件",
    )
    sdk_sample.add_argument("--root")
    _add_configuration_arguments(sdk_sample)
    sdk_sample.set_defaults(handler=_cmd_verify_sdk_sample)

    verify = subparsers.add_parser("verify", help="执行白名单验证 gate 并保存日志")
    verify.add_argument(
        "--gate",
        required=True,
        choices=(
            "docs",
            "shader-includes",
            "module-graph",
            "project-check",
            "project-build",
            "project-validate",
            "sdk-sample",
            "cmake-build",
        ),
    )
    verify.add_argument("--target")
    verify.add_argument("--project-file")
    verify.add_argument("--preset", default="engine")
    verify.add_argument("--configuration", choices=("Debug", "Release"), default="Debug")
    verify.add_argument("--task", default="manual")
    verify.add_argument("--output-root", default=".tmp/verification")
    verify.add_argument("--root")
    verify.set_defaults(handler=_cmd_verify)

    hygiene = subparsers.add_parser(
        "check-repository",
        help="检查暂存区或 Git 范围中的大 blob",
    )
    hygiene.add_argument("--root")
    hygiene.add_argument("--range")
    hygiene.add_argument("--staged", action="store_true")
    hygiene.add_argument("--warning-bytes", type=int, default=50 * 1024 * 1024)
    hygiene.add_argument("--block-bytes", type=int, default=100 * 1024 * 1024)
    hygiene.set_defaults(handler=_cmd_check_repository)

    shader = subparsers.add_parser("check-shader-includes", help="检查虚拟 Shader include")
    shader.add_argument("--root")
    shader.set_defaults(handler=_cmd_check_shader)

    hooks = subparsers.add_parser("install-git-hooks", help="安装仓库卫生 Git hooks")
    hooks.add_argument("--root")
    hooks.add_argument("--force", action="store_true")
    hooks.set_defaults(handler=_cmd_install_git_hooks)

    dlss = subparsers.add_parser("validate-dlss", help="运行 DLSS/TAA 自动化验证")
    dlss.add_argument("--root")
    dlss.add_argument("--configuration", choices=("Release", "Debug"), default="Release")
    dlss.add_argument("--project", default="Projects/PBR/PBR.dsmproj")
    dlss.add_argument("--scene", default="/Game/Scenes/DlssValidation.dsmscene")
    dlss.add_argument("--resolution", default="1600x1024")
    dlss.add_argument("--frames", type=int, default=360)
    dlss.add_argument("--warmup", type=int, default=None)
    dlss.add_argument("--scenario", choices=("benchmark", "events"), default="benchmark")
    dlss.add_argument("--pipeline", action="append", choices=("forward", "deferred"))
    dlss.add_argument(
        "--mode",
        action="append",
        choices=(
            "taa",
            "dlss-quality",
            "dlss-balanced",
            "dlss-performance",
            "dlss-ultra-performance",
            "dlaa",
        ),
    )
    dlss.add_argument("--screenshots", action="store_true")
    dlss.add_argument("--screenshot-frames", type=int, default=1)
    dlss.add_argument("--nsight-capture", action="store_true")
    dlss.add_argument("--debug-layer", action="store_true")
    dlss.add_argument("--vsync", action="store_true")
    dlss.add_argument("--output-directory", default="")
    dlss.set_defaults(handler=_cmd_validate_dlss)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="dsm",
        description="DSMEngine 跨平台开发者 CLI",
    )
    parser.add_argument("--version", action="version", version=f"dsm {__version__}")
    subparsers = parser.add_subparsers(
        dest="command",
        required=True,
        metavar="<command>",
    )
    _add_project_commands(subparsers)
    _add_tool_commands(subparsers)
    return parser


def main(arguments: Sequence[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    parser = build_parser()
    args, unknown = parser.parse_known_args(arguments)
    if unknown and not getattr(args, "accepts_unknown", False):
        parser.error("unrecognized arguments: " + " ".join(unknown))
    args.unknown = unknown
    try:
        result = args.handler(args)
        return int(result or 0)
    except CommandError as error:
        print(f"error: {error}", file=sys.stderr)
        return error.returncode or 1
    except DsmError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        return 130
