# RenderDoc 与 Streamline 截帧冲突

## 症状

应用程序通过 RenderDoc 启动后可以正常渲染，但 F11、F12 或 `Capture Frame` 无法生成截帧。

## 原因

GLFW 默认会创建 OpenGL 上下文。RenderDoc 会把该 OpenGL 上下文识别为主图形 API，只建立 OpenGL 帧捕获器，无法跟踪真正的 D3D12 交换链。

`sl.interposer.dll` 还会在 RenderDoc 注入前加载并 hook DXGI 的交换链创建、`Present` 和 `Present1`，进一步干扰帧边界识别。

RenderDoc 会禁用 NVAPI，因此 DLSS 在 RenderDoc 下本来就不可用。

## 当前处理

Window 使用 `GLFW_NO_API` 创建原生窗口，不再创建 OpenGL 上下文。

仅使用 `--no-streamline` 不足以绕开静态导入的 `sl.interposer.dll`。捕获构建需要在构建期关闭 Streamline：

```powershell
xmake f -m debug --dsm_streamline=n
xmake build PBR
```

输出位于 `Projects/PBR/Binaries/Debug-Capture/`，依赖原生 `d3d12.dll` 和 `dxgi.dll`，不会加载 `sl.interposer.dll`。CMake 使用 `-DDSM_ENABLE_STREAMLINE=OFF`。

捕获完成后恢复普通 Debug 构建：

```powershell
xmake f -m debug --dsm_streamline=y
xmake build PBR
```

## 启动配置

- 可执行文件：`Projects/PBR/Binaries/Debug-Capture/PBR.exe`
- 工作目录：仓库根目录
- 项目可以通过启动参数加载，也可以在 UI 中选择加载

排查 PSO 或资源状态问题时，可以启用 RenderDoc 的 API Validation。RenderDoc 日志应识别 D3D12，而不是 OpenGL。
