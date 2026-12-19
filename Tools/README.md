# 工具目录

这里放置小型项目辅助脚本。

## 规则

- 优先包装已有项目命令，不要引入新的构建系统。
- 脚本应保持确定性，并写清用途。
- 不要在这里提交生成二进制或大型日志。
- 需要环境变量或外部工具时，在脚本顶部说明。

当前辅助工具：

- `Verify.ps1`：执行白名单验证 gate，写入完整日志和 `status.raw.json`，终端只返回摘要。
- `CheckShaderIncludes.ps1`：检查 shader include 是否使用合法虚拟根、目标是否存在且未越界。
- `CheckRepositoryHygiene.ps1`：检查暂存内容或 Git 范围中的普通大 blob；超过 50 MiB 提醒，超过 100 MiB 阻断。
- `InstallGitHooks.ps1`：可选安装调用仓库卫生门禁的提交与推送 hook。

`Verify.ps1` 示例：

```powershell
.\Tools\Verify.ps1 -Gate docs -Task docs-change
.\Tools\Verify.ps1 -Gate xmake-build -Target PBR -Task pbr-change
.\Tools\Verify.ps1 -Gate project-build -ProjectFile Projects\PBR\PBR.dsmproj -BuildSystem cmake
```
