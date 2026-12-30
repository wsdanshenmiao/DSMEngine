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
cmake --preset renderlab-capture
cmake --build --preset renderlab-capture-debug
```

Engine 闭包位于 `Engine/Binaries/Debug-Capture/`，项目模块位于
`Projects/RenderLab/Binaries/Debug-Capture/`；Runtime 依赖原生 `d3d12.dll`/`dxgi.dll`，
不会加载 `sl.interposer.dll`。`renderlab-capture` preset 通过 `DSM_ENABLE_STREAMLINE=OFF` 关闭 Streamline。

捕获完成后恢复普通 Debug 构建：

```powershell
cmake --preset renderlab
cmake --build --preset renderlab-debug
```

## 启动配置

- 可执行文件：`Engine/Binaries/Debug-Capture/DSMEngine.exe`
- 启动参数：`--no-streamline --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug-Capture\RenderLab.runtime.json`
- 工作目录：仓库根目录
- Runtime Host 通过显式项目与 runtime manifest 参数加载项目

排查 PSO 或资源状态问题时，可以启用 RenderDoc 的 API Validation。RenderDoc 日志应识别 D3D12，而不是 OpenGL。
