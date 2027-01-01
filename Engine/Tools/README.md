# 工具目录

DSMEngine 工具链分为三层，PowerShell 不再承担实现或兼容包装：

- CMake 负责构建图、目标依赖、编译链接、简单复制和调用 Host 工具。
- C++ Host 工具 `DSMTool`（`Engine/Tools/DSMTools/`）负责模块图校验、Runtime closure、SDK、runtime manifest 等强类型逻辑。
- Python 3 标准库 CLI（`Engine/Tools/dsm.py`、`Engine/Tools/dsm/`）负责 configure/build/run/validate、DXC 安装、验证 gate、仓库检查和 CI 编排。

`DSMTool` 只依赖 C++ 标准库与仓库 `nlohmann/json`，不链接 Runtime、Editor 或第三方图形库。CMake 后置动作通过 `$<TARGET_FILE:DSMTool>` 调用它，并把 `dsm_modules.json`、配置目录和输出路径直接传入。

## 常用命令

默认工作目录为仓库根目录：

```powershell
python Engine\Tools\dsm.py configure --preset engine
python Engine\Tools\dsm.py install-dxc
python Engine\Tools\dsm.py check Projects\RenderLab\RenderLab.dsmproj
python Engine\Tools\dsm.py build Projects\RenderLab\RenderLab.dsmproj
python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj
python Engine\Tools\dsm.py run Projects\RenderLab\RenderLab.dsmproj -- --validate-runtime
python Engine\Tools\dsm.py editor Projects\RenderLab\RenderLab.dsmproj --headless -- --validate-project
```

也可以在 `Engine/Tools/` 下使用模块入口：

```powershell
python -m dsm --help
```

`dsm` 命令：

- 项目编排：`configure`、`check`、`build`、`run`、`editor`、`validate`。
- Host 工具编排：`stage-sdk`、`verify-module-graph`。
- 依赖与验证：`install-dxc`、`verify`、`check-shader-includes`、`check-repository`、`install-git-hooks`。

`run`、`editor`、`validate` 和 `configure`/`build` 接受未知尾随参数并转发给目标程序或 CMake；参数较多时建议加 `--` 分隔。项目路径既可以是仓库内相对路径，也可以是仓库外绝对路径。

## DSMTool 子命令

`DSMTool` 输出在 `build/cmake/<preset>/tools/<Config>/DSMTool.exe`，可由 CMake 自动构建，也可直接验证：

```powershell
cmake --build build/cmake/renderlab --config Debug --target DSMTool
.\build\cmake\renderlab\tools\Debug\DSMTool.exe self-test
```

子命令职责：

- `stage-runtime`：遍历 `dsm_modules.json` 的公开/私有依赖，复制共享 DLL/可选 PDB、DXC、Streamline，并生成兼容的 `dsm.<Target>.closure.json`。
- `stage-sdk`：在 `Engine/Binaries/<Config>[-Capture]/` 生成 `Sdk/` 与 `ImportLibs/`：`Sdk/Include/` 含 Contracts、全部 Runtime 模块的 `Public/`、EnTT 与 Boost.PFR 头文件，`Sdk/Schema/` 含两份 JSON Schema，`ImportLibs/` 含 `DSMEngineRuntime.lib`，`Sdk/sdk.json` 记录 include 与 importLibs 的 SHA-256 清单。
- `generate-runtime-manifest`：按项目声明合并模块条目，保持 runtime manifest schema、projectId、相对路径和 ABI 字段。
- `validate-module-graph`：校验模块图、项目 schema 和 runtime manifest，支持 `--json`。
- `self-test`：在不依赖外部测试框架的临时目录内覆盖依赖遍历、错误输入、可选 PDB、DXC/Streamline 开关、runtime/SDK 产物。

`validate-module-graph` 与 `stage-runtime` 会拒绝重复模块、缺失依赖、循环依赖、非法文件名、绝对部署路径和越出根目录的相对路径。

## 交叉编译策略

原生构建默认 `DSM_BUILD_HOST_TOOLS=ON`，在当前宿主平台构建 `DSMTool`。交叉编译目标架构时必须由配置阶段明确分离：

```text
-DCMAKE_TOOLCHAIN_FILE=<target-toolchain>
-DDSM_BUILD_HOST_TOOLS=OFF
-DDSM_HOST_TOOL=<原生平台 DSMTool 可执行文件>
```

缺少这两个设置或试图在交叉编译时构建 Host 工具会直接配置失败，不会静默执行目标架构二进制。原生构建也可用 `DSM_HOST_TOOL` 覆盖，但必须指向存在的文件。

## 验证入口

`verify` 保持白名单 gate、退出码和日志协议，完整 stdout/stderr 写入 `.tmp/verification/<task>/<gate>/<timestamp>/`：

```powershell
python Engine\Tools\dsm.py verify --gate docs --task docs-change
python Engine\Tools\dsm.py verify --gate cmake-build --preset renderlab --target RenderLabModule --task renderlab-change
python Engine\Tools\dsm.py verify --gate project-build --project-file Projects\RenderLab\RenderLab.dsmproj
python Engine\Tools\dsm.py verify --gate project-validate --project-file Projects\RenderLab\RenderLab.dsmproj
```

退出码为 `0` 通过、`1` 验证失败、`2` 前置条件阻塞；`status.raw.json` 记录命令、时间、实际进程退出码、产物和诊断摘要。

Python CLI 与检查逻辑使用标准库 `unittest`：

```powershell
python -m unittest discover -s Engine\Tools\dsm\tests -v
```

仓库卫生门禁保持 GitHub 阈值：超过 50 MiB 提醒，超过 100 MiB 阻断。

```powershell
python Engine\Tools\dsm.py check-repository --staged
python Engine\Tools\dsm.py check-repository --range origin/main..HEAD
python Engine\Tools\dsm.py install-git-hooks
```

## 目录规则

- 输入路径必须解析并校验边界；递归清理前确认目标位于预期输出目录。
- 不清理与当前任务无关的构建或用户产物。
- 不在日志中记录凭据或敏感值；除首次配置自动安装固定版本 DXC 外不增加网络副作用，下载必须校验固定 SHA-256。
- 完整日志写入 `.tmp/verification/`，终端只保留退出码、摘要和产物路径。
