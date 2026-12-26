from __future__ import annotations

import contextlib
import hashlib
import io
import json
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock


TOOLS_DIR = Path(__file__).resolve().parents[2]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from dsm import install as dxc_install  # noqa: E402
from dsm.checks import (  # noqa: E402
    check_repository_hygiene,
    check_shader_includes,
    install_git_hooks,
)
from dsm.cli import build_parser  # noqa: E402
from dsm.common import DsmError, find_cmake  # noqa: E402
from dsm.verify import run_verify  # noqa: E402


def run_git(root: Path, *arguments: str) -> None:
    completed = subprocess.run(
        ["git", "-C", str(root), *arguments],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if completed.returncode != 0:
        raise AssertionError(
            f"git {' '.join(arguments)} failed: {completed.stderr}"
        )


class CliSurfaceTests(unittest.TestCase):
    def test_removed_redundant_aliases(self) -> None:
        parser = build_parser()
        command_action = next(
            action
            for action in parser._actions
            if getattr(action, "dest", None) == "command"
        )
        choices = command_action.choices
        self.assertIn("verify-module-graph", choices)
        self.assertIn("check-repository", choices)
        self.assertNotIn("check-module-graph", choices)
        self.assertNotIn("check-repository-hygiene", choices)


class CmakeDiscoveryTests(unittest.TestCase):
    def test_accepts_supported_cmake_from_path(self) -> None:
        completed = subprocess.CompletedProcess(
            [],
            0,
            stdout="cmake version 4.2.0\n\nCMake suite maintained by Kitware\n",
            stderr="",
        )
        with (
            mock.patch("dsm.common.Path.is_file", return_value=False),
            mock.patch("dsm.common.shutil.which", return_value="C:/tools/cmake.exe"),
            mock.patch("dsm.common.subprocess.run", return_value=completed),
        ):
            self.assertEqual(find_cmake(), "C:/tools/cmake.exe")

    def test_rejects_older_cmake_with_actionable_error(self) -> None:
        completed = subprocess.CompletedProcess(
            [],
            0,
            stdout="cmake version 4.1.2\n\nCMake suite maintained by Kitware\n",
            stderr="",
        )
        with (
            mock.patch("dsm.common.Path.is_file", return_value=False),
            mock.patch("dsm.common.shutil.which", return_value="C:/tools/cmake.exe"),
            mock.patch("dsm.common.subprocess.run", return_value=completed),
        ):
            with self.assertRaises(DsmError) as context:
                find_cmake()
        message = str(context.exception)
        self.assertIn("4.2.0", message)
        self.assertIn("4.1.2", message)


class DxcInstallTests(unittest.TestCase):
    def _fake_archive(self) -> bytes:
        architecture = dxc_install._dxc_architecture()
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w") as bundle:
            bundle.writestr(f"bin/{architecture}/dxc.exe", b"dxc")
            bundle.writestr(f"bin/{architecture}/dxcompiler.dll", b"compiler")
            bundle.writestr(f"bin/{architecture}/dxil.dll", b"dxil")
            bundle.writestr("inc/dxcapi.h", b"header")
            bundle.writestr("inc/d3d12shader.h", b"header")
            bundle.writestr(f"lib/{architecture}/dxcompiler.lib", b"lib")
            bundle.writestr("readme.txt", b"kit")
        return buffer.getvalue()

    def test_install_from_cached_archive_and_idempotence(self) -> None:
        archive_bytes = self._fake_archive()
        architecture = dxc_install._dxc_architecture()
        release = {
            "url": "https://example.invalid/dxc.zip",
            "sha256": hashlib.sha256(archive_bytes).hexdigest(),
        }
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            downloads = root / "build" / "downloads"
            downloads.mkdir(parents=True)
            (downloads / "dxc-1.8.2405.zip").write_bytes(archive_bytes)
            with mock.patch.dict(dxc_install.DXC_RELEASES, {"1.8.2405": release}):
                with contextlib.redirect_stdout(io.StringIO()):
                    self.assertEqual(
                        dxc_install.install_dxc(root_value=str(root)),
                        0,
                    )
                destination = root / "build" / "dependencies" / "dxc-1.8.2405"
                metadata = json.loads(
                    (destination / "dxc.json").read_text(encoding="utf-8")
                )
                self.assertEqual(metadata["version"], "1.8.2405")
                self.assertEqual(metadata["sha256"], release["sha256"])
                self.assertTrue((destination / "bin" / "dxcompiler.dll").is_file())
                self.assertTrue((destination / "bin" / "dxil.dll").is_file())
                self.assertTrue((destination / "bin" / "dxc.exe").is_file())
                self.assertTrue((destination / "include" / "dxcapi.h").is_file())
                self.assertTrue(
                    (destination / "include" / "d3d12shader.h").is_file()
                )
                self.assertTrue((destination / "lib" / "dxcompiler.lib").is_file())
                self.assertFalse((destination / "bin" / architecture).exists())
                with mock.patch.object(
                    dxc_install.urllib.request,
                    "urlopen",
                    side_effect=AssertionError("idempotent install must not download"),
                ):
                    with contextlib.redirect_stdout(io.StringIO()):
                        self.assertEqual(
                            dxc_install.install_dxc(root_value=str(root)),
                            0,
                        )

    def test_download_and_reject_hash_mismatch(self) -> None:
        archive_bytes = self._fake_archive()
        release = {
            "url": "https://example.invalid/dxc.zip",
            "sha256": "0" * 64,
        }
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            with mock.patch.dict(dxc_install.DXC_RELEASES, {"1.8.2405": release}):
                with mock.patch.object(
                    dxc_install.urllib.request,
                    "urlopen",
                    return_value=io.BytesIO(archive_bytes),
                ):
                    with self.assertRaises(DsmError):
                        dxc_install.install_dxc(root_value=str(root))
            self.assertFalse(
                (
                    root
                    / "build"
                    / "dependencies"
                    / "dxc-1.8.2405"
                    / "bin"
                    / "dxcompiler.dll"
                ).exists()
            )

    def test_unsupported_version(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises(DsmError):
                dxc_install.install_dxc(
                    root_value=directory,
                    version="0.0.0",
                )


class ShaderAndRepositoryChecksTests(unittest.TestCase):
    def test_shader_include_check_accepts_valid_mounts(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            engine_shaders = root / "Engine" / "Shaders"
            project_shaders = root / "Projects" / "Sample" / "Shaders"
            engine_shaders.mkdir(parents=True)
            project_shaders.mkdir(parents=True)
            (engine_shaders / "Common.hlsli").write_text("// common\n", encoding="utf-8")
            (engine_shaders / "Main.hlsl").write_text(
                '#include "/EngineShaders/Common.hlsli"\n',
                encoding="utf-8",
            )
            (project_shaders / "Local.hlsli").write_text("// local\n", encoding="utf-8")
            (project_shaders / "Main.hlsl").write_text(
                '#include "/GameShaders/Local.hlsli"\n'
                '#include "/EngineShaders/Common.hlsli"\n',
                encoding="utf-8",
            )
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                self.assertEqual(check_shader_includes(str(root)), 0)
            self.assertIn("passed", output.getvalue())

    def test_shader_include_check_rejects_missing_and_traversal(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            shaders = root / "Engine" / "Shaders"
            shaders.mkdir(parents=True)
            (shaders / "Bad.hlsl").write_text(
                '#include "/EngineShaders/../Outside.hlsl"\n',
                encoding="utf-8",
            )
            stderr = io.StringIO()
            with contextlib.redirect_stderr(stderr):
                with self.assertRaises(DsmError):
                    check_shader_includes(str(root))
            self.assertIn("invalid path segment", stderr.getvalue())

    def test_repository_hygiene_warning_and_block(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            run_git(root, "init")
            warning = root / "warning.bin"
            warning.write_bytes(b"1234")
            run_git(root, "add", "warning.bin")
            stdout = io.StringIO()
            stderr = io.StringIO()
            with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
                code = check_repository_hygiene(
                    root_value=str(root),
                    staged=True,
                    warning_bytes=3,
                    block_bytes=5,
                )
            self.assertEqual(code, 0)
            self.assertIn("1 个提醒", stdout.getvalue())
            self.assertIn("WARNING", stderr.getvalue())

            blocking = root / "block.bin"
            blocking.write_bytes(b"123456")
            run_git(root, "add", "block.bin")
            stdout = io.StringIO()
            stderr = io.StringIO()
            with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
                code = check_repository_hygiene(
                    root_value=str(root),
                    staged=True,
                    warning_bytes=3,
                    block_bytes=5,
                )
            self.assertEqual(code, 1)
            self.assertIn("Repository hygiene failed", stderr.getvalue())

    def test_install_git_hooks_uses_python_cli(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            run_git(root, "init")
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                self.assertEqual(install_git_hooks(root_value=str(root)), 0)
            hooks = root / ".git" / "hooks"
            pre_commit = (hooks / "pre-commit").read_text(encoding="utf-8")
            pre_push = (hooks / "pre-push").read_text(encoding="utf-8")
            self.assertIn("check-repository", pre_commit)
            self.assertIn("origin/main..HEAD", pre_push)
            self.assertNotIn("pwsh", pre_commit + pre_push)


class VerifyProtocolTests(unittest.TestCase):
    def test_docs_gate_writes_summary_and_status(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            run_git(root, "init")
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                code = run_verify(
                    gate="docs",
                    root_value=str(root),
                    task="unit-test",
                    output_root=".tmp/verification",
                )
            self.assertEqual(code, 0)
            status_files = list(
                (root / ".tmp" / "verification").rglob("status.raw.json")
            )
            self.assertEqual(len(status_files), 1)
            status = json.loads(status_files[0].read_text(encoding="utf-8"))
            self.assertEqual(status["status"], "pass")
            self.assertEqual(status["exit_code"], 0)
            self.assertEqual(status["gate"], "docs")
            self.assertIn("status:", output.getvalue())


if __name__ == "__main__":
    unittest.main()
