# Streamline SDK

本目录固定使用 NVIDIA Streamline SDK `2.14.16` 的最小运行子集。

- 来源：`https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16`
- 运行时目录：`bin/x64`
- 导入库：`lib/x64/sl.interposer.lib`
- 许可文本：`licenses`

当前接入仅启用 DLSS Super Resolution/DLAA 所需的 Streamline、PCL 和 DLSS 插件。
更新 SDK 时同步替换头文件、库、运行库和许可文本。

## 版本化运行文件

为了让干净克隆可以直接按默认配置构建，以下最小运行子集直接保存在普通 Git 中，
不使用 Git LFS：

- `bin/x64/NvLowLatencyVk.dll`
- `bin/x64/nvngx_dlss.dll`
- `bin/x64/sl.common.dll`
- `bin/x64/sl.dlss.dll`
- `bin/x64/sl.interposer.dll`
- `bin/x64/sl.pcl.dll`
- `lib/x64/sl.interposer.lib`

仓库不保存完整 Streamline SDK、PDB、示例和未启用插件。构建系统会按默认
Streamline 配置把上述运行 DLL 复制到最终可执行文件目录。

## 应用身份

- `streamline.applicationId` 是 NVIDIA 分配的应用 ID；`0` 仅用于本地开发，正式发布必须替换。
- `streamline.projectId` 是项目级 GUID，用于区分不同工程并匹配 NVIDIA 应用配置。项目可通过 `Config/DefaultEngine.json` 覆盖引擎默认值。
- `applicationId=0` 时必须提供有效的 `projectId`，否则 NGX DLSS Feature 可能无法通过支持检查。
- `streamline.engineVersion` 用于项目 ID 未命中时匹配引擎级配置。
- `projectId` 接受标准 `xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx` 形式和带花括号形式；格式错误时不会传给 Streamline，并会记录警告。
