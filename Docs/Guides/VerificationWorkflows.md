# 验证工作流

本文维护 DSMEngine 当前可用的常用验证 workflow。仓库级验证协议见 `Docs/Verification.md`。

## 文档与 Harness 改动

适用范围：

- `AGENTS.md`
- `PLANS.md`
- `Docs/`
- `.agents/`
- `Engine/Tools/README.md`

检查方式：

1. 阅读受影响文档，确认入口、路径和目录描述一致。
2. 从仓库根目录运行：

   ```powershell
   git diff --check
   ```

3. 如涉及新增路径，确认目录实际存在。

成功标准：

- Markdown 内容可读。
- 路径引用能在仓库中找到，或明确说明是未来预留路径。
- `git diff --check` 没有空白错误。

## C++ 构建验证

适用范围：

- `Engine/Source/Runtime/`
- `Engine/Source/Editor/`
- `Projects/RenderLab/`
- 影响编译的头文件、源文件或模块本地 `CMakeLists.txt`。

默认工作目录：仓库根目录。

首次配置前安装固定版本 DXC：

```powershell
python Engine\Tools\dsm.py install-dxc
```

构建 Engine 与 Editor：

```powershell
cmake --preset engine
cmake --build --preset engine-debug
```

构建 RenderLab 的 Host、Runtime 模块和项目 Tools（`build.tools` 非空时）：

```powershell
cmake --preset renderlab
cmake --build --preset renderlab-debug
```

或只构建单个目标：

```powershell
cmake --build build/cmake/renderlab --config Debug --target RenderLabModule
```

成功标准：

- 命令退出码为 0。
- 没有新增编译或链接错误。
- 如果只构建部分目标，需要说明为什么足以覆盖本次改动。

## 渲染与编辑器人工验证

适用范围：

- 渲染管线。
- HLSL 着色器。
- GPU 资源创建、绑定、生命周期。
- 场景加载、材质、灯光、阴影、后处理。
- 编辑器 viewport 或 ImGui 面板。

默认工作目录：仓库根目录。

命令：

```powershell
cmake --preset renderlab
cmake --build --preset renderlab-debug
python Engine\Tools\dsm.py run Projects\RenderLab\RenderLab.dsmproj
```

记录内容：

- 使用的 project 或 scene。
- 相机视角或编辑器操作路径。
- 预期视觉结果。
- 实际观察结果。
- 截图、录像或 RenderDoc capture 路径，如有。

成功标准：

- `DSMEngineHost`、`DSMEditorHost`、`RenderLabModule` 能构建，Host 能加载项目模块并启动。
- 目标路径无明显崩溃、黑屏、资源缺失或断言。
- 用户可见行为符合本次任务定义。

## 构建图或模块目录验证

适用范围：

- 模块目录的 `CMakeLists.txt`。
- `Engine/BuildSystem/`。
- 新增源文件或 shader 文件的构建集成。
- `.dsmproj` 的 `runtime.modules`、`build.tools` 声明和模块 `CMakeLists.txt`。

默认工作目录：仓库根目录。

命令：

```powershell
cmake --preset renderlab
python Engine\Tools\dsm.py verify-module-graph `
  --manifest build\cmake\renderlab\generated\dsm_modules.json `
  --project-file Projects\RenderLab\RenderLab.dsmproj
cmake --build --preset renderlab-debug
```

成功标准：

- 配置和构建通过。
- CMake 生成的模块图与 `.dsmproj` 和模块 `CMakeLists.txt` 一致。
- 新增文件被正确纳入对应模块目录的 `CMakeLists.txt`，或明确说明不应纳入构建。

## Release 或性能敏感验证

适用范围：

- 优化路径。
- 条件编译。
- 资源生命周期。
- 只在 release 暴露的问题。

默认工作目录：仓库根目录。

命令：

```powershell
cmake --preset renderlab
cmake --build --preset renderlab-release
```

Capture 配置：

```powershell
cmake --preset renderlab-capture
cmake --build --preset renderlab-capture-debug
```

成功标准：

- release 或 capture 构建通过。
- 如任务要求性能结论，必须记录测试场景、指标、采样方式和对比基线。
