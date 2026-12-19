# 工具目录

这里放置小型项目辅助脚本。

## 规则

- 优先包装已有项目命令，不要引入新的构建系统。
- 脚本应保持确定性，并写清用途。
- 不要在这里提交生成二进制或大型日志。
- 需要环境变量或外部工具时，在脚本顶部说明。

可考虑的辅助工具：

- `PBR` 构建与运行包装脚本。
- 日志收集脚本。
- `CheckShaderIncludes.ps1`：检查 shader include 是否使用合法虚拟根、目标是否存在且未越界。
- `PackAssets.ps1`：从显式 payload 生成可复现 Asset Pack，并回写大小与 SHA-256。
- `FetchAssets.ps1`：下载或读取本地归档，校验后安全安装到项目内容目录。
- `CheckRepositoryHygiene.ps1`：检查暂存内容或 Git 范围中的普通大 blob。
- `InstallGitHooks.ps1`：可选安装调用仓库卫生门禁的提交与推送 hook。
