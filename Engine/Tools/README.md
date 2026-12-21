# 工具目录

这里放置 Engine 侧的小型项目辅助脚本。

## 规则

- 优先包装已有项目命令，不要引入新的构建系统。
- 脚本应保持确定性，并写清用途。
- 不要在这里提交生成二进制或大型日志。
- 需要环境变量或外部工具时，在脚本顶部说明。

当前辅助工具：

- `Verify.ps1`：执行白名单验证 gate，写入完整日志和 `status.raw.json`，终端只返回摘要。
- `dsm.ps1`：统一项目入口，支持 `check`、`build`、`run`、`editor`、`validate`、`plugin`。
- `VerifyModuleGraph.ps1`：校验项目/插件 schema、运行 manifest；传入 CMake 生成的 `dsm_modules.json` 时同时校验模块依赖、目标重名和循环。
- `VerifySdkSample.ps1`：只用 staged SDK 编译 SamplePlugin，检查无 Editor/ImGui/Runtime 导入，并交给 EditorHost 加载。
- `StageRuntimeClosure.ps1`：按 CMake 配置期生成的模块图部署共享 DLL/PDB、固定版本 DXC、Streamline 和闭包清单。
- `StageSdk.ps1`：生成 `Sdk/` 与 `ImportLibs/` 分离的 SDK 目录。
- `GenerateRuntimeManifest.ps1`、`GeneratePluginManifest.ps1`、`StagePluginArtifact.ps1`：生成/部署项目模块与插件 manifest，并清理导入库/ilk 等中间副产物。
- `InstallDxc.ps1`：下载并校验固定版本 DXC 1.8.2405 到 `build/dependencies/`。
- `CheckShaderIncludes.ps1`：检查 shader include 是否使用合法虚拟根、目标是否存在且未越界。
- `CheckRepositoryHygiene.ps1`：检查暂存内容或 Git 范围中的普通大 blob；超过 50 MiB 提醒，超过 100 MiB 阻断。
- `InstallGitHooks.ps1`：可选安装调用仓库卫生门禁的提交与推送 hook。

`Verify.ps1` 示例：

```powershell
.\Engine\Tools\Verify.ps1 -Gate docs -Task docs-change
.\Engine\Tools\Verify.ps1 -Gate cmake-build -Preset pbr -Target PBRModule -Task pbr-change
.\Engine\Tools\Verify.ps1 -Gate project-build -ProjectFile Projects\PBR\PBR.dsmproj
.\Engine\Tools\Verify.ps1 -Gate project-validate -ProjectFile Projects\PBR\PBR.dsmproj
```
