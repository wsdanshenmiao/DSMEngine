# 模块 Public 边界与项目/插件扩展体系重构

## 恢复摘要 (Resume)

状态：completed | 最后更新：2026-12-24
当前里程碑：M7 完成
下一步：无；本计划已归档到 `Docs/ExecPlans/Completed/`
阻塞与待确认：无
最近一次有效验证：Debug/Release 的 Engine、RenderLab、RenderLab-Capture 构建通过；全部 Engine 单元/GPU/ImGui/插件契约测试、SDK 样例、外部项目 Host 验证、导出与依赖审计通过
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、`Docs/Verification.md`、`Engine/Tests/Integration/VerifyExternalProject.ps1`、`Engine/Tools/StageSdk.ps1`、`Engine/Tools/VerifyModuleGraph.ps1`

## 摘要 (Summary)

本计划承接已完成的 `2026-12-20-PluginReadyEngineArchitecture.md` 和
`2026-12-21-UnifyCMakeBuild.md`，不重做已经落地的 Host、项目模块、插件加载和 CMake-only
迁移，而是修正其中遗留的三个结构问题：

1. 顶层 `Engine/Source/Public` 与模块自己的 `Public/` 概念冲突，集中目录同时承担
   Engine Facade、项目模块契约、插件契约和 Schema，边界不清晰。
2. 当前 CMake 把 `Engine/Source`、`Engine` 和第三方 include 目录作为
   `DSMEngineRuntime` 的 `PUBLIC` 接口传播给项目模块，同时大量内部头文件使用
   `DSM_RUNTIME_API`，导致项目模块实际上可以包含内部头文件并链接部分内部 C++ 符号。
3. 插件 Host 服务集中在一个大结构体中，项目代码也缺少可直接使用的公共 Scene/组件接口；
   随着项目和插件增长，接口会继续膨胀或泄漏内部实现。

完成后应达到以下可观察结果：

- Engine 逻辑模块各自拥有 `Public/` 和 `Private/`，保留 `Runtime/<Module>/...` include 路径；
  项目模块可以直接包含 `Runtime/Scene/Scene.h` 等模块 Public 接口，但不能包含对应
  `Private/` 或未向项目开放的内部头文件。
- 模块 Public 根下不再机械重复 `Runtime/<Module>/` 或 `DSM/` 层级；头文件直接放在 `Public/`
  根下或具有真实领域含义的子目录中，Private 保留 `D3D12`、`Component`、`Object`、`Collision`
  等实现边界。
- `Engine/Source/Public` 被迁移并退役；顶层 `Engine/Source/Contracts/DSM/` 只保留跨
  Engine/项目/插件/工具边界的稳定协议与 Schema，顶层 `Engine/Source/Private` 被移除。
- `DSMEngineRuntime.dll`、`DSMImGui.dll` 只导出明确声明的公共 ABI；内部静态模块、
  EnTT、Assimp、spdlog 等实现细节不再出现在导出表或项目 include 路径中。
- 项目 Runtime 模块仍只导出 `DSM_ProjectModule_GetApi`，可通过同构建、版本化 C++ SDK
  使用公共 Scene、GameObject 和 Engine 提供的组件门面；项目模块不拥有 `main`。
- 插件改为“纯 C 固定入口 + 按能力查询的版本化服务表”，不再把所有 Host 能力堆进
  `DSMPluginHostServicesV1`；Runtime/Editor 服务集合分离，令牌和卸载保护保持有效。
- 现有短期外部项目构建能力（`DSM_PROJECT_FILE`、`project` preset、`dsm.ps1` 外部路径）
  保留并纳入正式自动化验证。

明确不做：

- 不把每个 Engine 逻辑模块拆成独立 DLL，不引入 UBT/Build.cs 或新的构建系统。
- 不实现 Live Coding、函数级补丁、编辑器内项目模块替换热重载。
- 不实现同一 Editor 进程内切换项目，不实现进程隔离插件或 Shipping Monolithic。
- 不重写 Graphics/RenderCore/Render/Scene/Shader 算法，只调整接口归属、可见性和生命周期。
- 不提供项目自定义跨 DLL ECS 组件类型系统；本计划开放 Engine 定义组件的项目使用接口。
- 不修改 `Engine/Source/ThirdParty/` 中的 vendor 源码或依赖版本；保持 ImGui 子模块既有
  dirty 状态不动。
- 不实现正式发布打包、内容 Cooking 或独立 `find_package(DSMEngine)` 项目构建体系。

## 背景 (Context)

### 已落地基线

- CMake-only 构建：各 Engine 模块目录持有自己的 `CMakeLists.txt`，由
  `dsm_add_engine_module()` 生成 `<Module>Objects` OBJECT 目标和 `<Module>` STATIC 目标。
- 物理 Runtime 边界只有一个 `DSMEngineRuntime.dll`，由 `dsm_add_runtime_facade()` 吸收所有
  Runtime OBJECT 目标；物理 Editor 边界为 `DSMImGui.dll` 和 `DSMEditor.dll`。
- 唯一进程入口为 Engine 侧 `DSMEngine.exe`（目标 `DSMEngineHost`）与
  `DSMEditorHost.exe`；项目只输出 `*Module.dll`、runtime manifest 和可选 Editor 插件。
- 插件已有 manifest、ABI/Host/phase 校验、注册令牌、事务回滚和卸载保护；
  `RenderLabTools.dll`、`Engine/Plugins/SamplePlugin` 及契约测试已运行。
- 当前工作区已实现短期外部项目构建支持：`DSM_PROJECT_FILE` 可指向仓库外
  `.dsmproj`，`project` preset 可配置外部项目，`dsm.ps1` 和
  `VerifyModuleGraph.ps1` 接受外部项目路径。这些改动尚未提交，是本计划 M4 的基线。

### 当前需要修正的事实

- `Engine/Source/Public/DSM/` 当前混合存放：
  - `ProjectModuleApi/DSMProjectModuleApi.h`
  - `PluginApi/DSMPluginApi.h`、`DSMPluginManager.h`
  - `Schema/*.json`
  - `Engine/DSMEngineRuntimeApi.h`
  - `Runtime/ProjectRuntimeApi.h`、`RuntimeOverlay.h`、`ImageIo.h`
  - `ImGui/DSMImGui.h`
  其中既包含跨产品契约，也包含应归属 Engine/Editor 模块的公共接口。
- `Engine/Source/Private/` 当前只有 `ThirdParty/PugixmlConfigOverride.h`，不是 Engine 私有
  接口根，也没有提供与 UE `Private/` 相同的模块隔离意义。
- `dsm_add_runtime_facade()` 当前把 `Engine/Source`、`Engine/Source/Public`、`Engine`
  声明为 `PUBLIC` include，并把 `EngineEnTT`、`EngineJson`、`EngineSpdlog` 等作为
  `PUBLIC` 链接依赖。项目模块链接 `DSMEngineRuntime` 后会递归获得这些目录。已确认生成的
  `RenderLabModule.vcxproj` 包含 `Engine/Source`、`Engine` 和第三方 include 路径，因此项目模块
  当前包含 `Runtime/Scene/Scene.h` 实际可以编译。
- 大量 Runtime 内部头文件仍带 `DSM_RUNTIME_API`，而所有模块 OBJECT 目标都定义
  `DSM_RUNTIME_BUILD`，因此部分内部 C++ 类被 `DSMEngineRuntime.dll` 导出；项目模块不仅
  能包含，还可能链接到内部符号。
- `Scene.h` 直接包含 `<entt/entt.hpp>` 并持有 registry，`GameObject.h` 的组件模板直接访问
  registry；原样移动到模块 Public 会把 EnTT、对象布局和模板实现暴露给项目。
- `DSMImGui.dll` 当前设置 `WINDOWS_EXPORT_ALL_SYMBOLS TRUE`，与显式最小导出方向不一致。

### 目标布局

```text
Engine/Source/
  Runtime/
    Math/
      Public/
        DirectXMath/
        Collision/
      Private/...
      CMakeLists.txt
    Core/
      Public/
        Event/
        Utils/
        VirtualFileSystem/
      Private/...
    Platform/
      Public/
        Input/
      Private/...
        Windows/
    Graphics/
      Public/
      Private/
        D3D12/
    RenderCore/
      Public/
        RenderGraph/
        Shader/
        Detail/
      Private/
        RenderGraph/
        Shader/
    Assets/
      Public/
      Private/...
    Scene/
      Public/
        Component/
      Private/
        Collision/
        Component/
        Object/
    Render/
      Public/
        Camera/
        Renderer/
        Upscaler/
      Private/...
    Project/
      Public/
      Private/
        Serializer/
    EngineRuntime/
      Public/
      Private/
    Facade/
    Launch/
  Editor/
    Public/
    Private/
    ImGui/
      Public/
      Private/
    Launch/
  Contracts/
    DSM/
      ProjectModuleApi/
      PluginApi/
      Schema/
  ThirdParty/
    ...
```

规则：

- 模块 `Public` 的 include 根是模块自己的 `Public/`；`DSMEngineProjectSdk` 把根映射为
  `Runtime/<Module>/` SDK 命名空间，因此项目仍使用 `#include "Runtime/Scene/Scene.h"`。
- `Public/Private` 内部不再重复模块名、`Runtime` 或 `DSM` 层级；只保留有真实技术含义的子目录。
  `Graphics/Private/D3D12/`、`Scene/Private/{Component,Object,Collision}/` 等边界必须保留。
- 模块自身源码可包含本模块 `Public` 和 `Private`；依赖模块只通过 CMake target 依赖获得
  对方 `Public`，不会自动获得 `Private`。
- 项目 SDK 通过显式 `DSMEngineProjectSdk` INTERFACE target 汇总允许项目使用的模块
  `Public` 根目录；项目链接该 target 和 `DSMEngineRuntime`，不直接获得全局
  `Engine/Source` 或第三方 include。
- `Contracts/DSM/` 只保存跨产品协议和 Schema；所有模块领域接口回到模块 `Public`。
- 逻辑模块保持 OBJECT/STATIC 并由 `DSMEngineRuntime.dll` 私有吸收，物理边界不变。

### 两层 ABI

1. **仓库内项目模块**
   - 与 Engine 同一次构建、同工具链、锁步重编译。
   - 可使用版本化 C++ 公共模块接口和 `DSMEngineProjectSdk`。
   - 跨 DLL 只使用固定宽度类型、公共值类型、不透明句柄或纯虚门面；不传递拥有所有权的
     STL 容器、EnTT、第三方类型或匿名布局。
   - 项目模块导出入口仍固定为 `DSM_ProjectModule_GetApi`，继续校验 `engineBuildId`。
2. **外部插件**
   - 使用 `Contracts/DSM/PluginApi` 中的纯 C ABI。
   - 使用 `DSMPluginApiV2` 固定入口、`DSMPluginContextV2` 和按服务 ID 查询的版本化服务表。
   - 插件源码只包含 Contracts 和 SDK 中的插件头文件，不链接 `DSMEngineRuntime.lib`、
     `DSMEditor.lib` 或 `DSMImGui.lib`。

## 实施计划 (Implementation Plan)

### 顺带收口的技术债

本计划直接涉及以下三条相邻技术债，应随对应里程碑一并关闭，而不是另立计划：

- `2026-12-11 动态链接`：由 M1/M2 的模块 Public/Private、项目 SDK 和显式导出审计收口。
- `2026-12-21 项目扩展接口`：由 M3/M4 的项目公共渲染管线扩展接口和项目 fixture 使用验证收口。
- `2026-12-13 构建性能`：由 M2/M7 的显式导出后 Release `/GL`、`/LTCG` 兼容性和链接/PDB/staging 评估收口。

Shader 缓存、DLSS、Shader 并发、插件隔离、模块热重载等项目不属于本计划范围，不随本次改动
强行处理。

### M0：基线冻结与回归检查

- 盘点 `Engine/Source/Public`、`Engine/Source/Private` 和所有 Runtime/Editor 头文件，形成
  “文件 → 目标模块 → Public/Private/Contracts 归属”清单。
- 记录当前 `DSMEngineRuntime.dll`、`DSMImGui.dll`、`DSMEditor.dll` 的导出符号和依赖；
  记录生成后的 `RenderLabModule.vcxproj` include 路径作为泄漏基线。
- 新增最小自动化检查骨架：
  - 正例：外部/仓库内项目模块包含 `Runtime/Scene/Scene.h` 并通过项目 SDK 编译。
  - 反例：项目模块包含 `Runtime/Scene/Private/...` 或未开放模块头文件必须编译失败。
  - 审计：`dumpbin /exports` 不含内部实现和第三方符号。
- 保留当前外部项目构建改动，补充 `.dsmproj` 位于 `Projects/` 之外时的自动检查。
- 删除 `CMakePresets.json` 中已不存在项目的 `raytracing`、`gaussiansplatting` 过期入口。

完成标准：形成可执行的边界检查，且后续每个里程碑都能用正例/反例/导出审计证明没有回退。

### M1：模块 Public/Private 布局与 CMake include 约束

- 为 `Runtime/{Math,Core,Platform,Graphics,RenderCore,Assets,Scene,Render,Project,EngineRuntime}`
  以及 Editor/ImGui 模块建立 `Public/`、`Private/`，迁移头文件和实现；尽量保持现有
  `#include "Runtime/..."`、`"Editor/..."` 拼写不变。
- 修改 `dsm_add_engine_module()`：
  - 模块自身构建使用 `Private`、`Public` 和私有第三方 include。
  - 对外只把本模块 `Public` 作为 `PUBLIC` include 传播。
  - 依赖通过 `PUBLIC_DEPS`/`PRIVATE_DEPS` 的 CMake target 传播，不再给每个模块全局
    `Engine/Source`、`Engine` 或第三方根目录。
- 修改 `dsm_add_runtime_facade()`：删除 `Engine/Source`、`Engine` 和第三方 include 的
  `PUBLIC` 传播；新增 `DSMEngineProjectSdk` INTERFACE target，只汇总项目允许使用的模块
  `Public` 根目录。
- `DSMProjects.cmake` 中项目模块链接 `DSMEngineProjectSdk` 与 `DSMEngineRuntime`；
  `dsm_add_manifest_plugin()` 继续只给插件暴露 Contracts 根目录。
- `testedModules` 测试目标显式获得被测模块 Private include，普通产品目标无权获得。
- 运行包含测试覆盖：
  - `RenderLabModule` 可包含 Scene/Core/Math 等公开模块头文件。
  - 项目模块不能包含任意模块 `Private/`。
  - 项目模块不能通过 `DSMEngineRuntime` 间接获得 EnTT/JSON/spdlog 目录。

完成标准：`RenderLabModule` 编译通过的合法 Public include 集合明确；非法 Private/内部模块
include 在编译期失败；`dsm_modules.json` 记录准确模块依赖和 include 元数据。

### M2：Contracts 目录迁移与 DLL 符号收敛

- 将 `Engine/Source/Public/DSM/ProjectModuleApi`、`PluginApi`、`Schema` 迁移到
  `Engine/Source/Contracts/DSM/`，同步所有 CMake、脚本、SDK、Schema 引用和 include 根。
- 将领域接口迁回所属模块 Public：
  - `EngineRuntimeApi.h`、`ProjectRuntimeApi.h`、`RuntimeOverlay.h`、`ImageIo.h` →
    对应的 `Contracts/` 或模块 `Public/` 根；不再保留集中 `Public/Runtime` 路径。
  - `DSMImGui.h` → `Editor/ImGui/Public/Editor/...` 或 Editor 公共模块。
  - `DSMPluginManager.h` 从插件 SDK 契约中移出，放到 Engine 内部 Host API。
- 移除顶层 `Engine/Source/Private`，把 `PugixmlConfigOverride.h` 移到第三方适配目录并更新
  `/FI` 引用。
- 为项目可见模块定义模块级导出宏（例如 `DSM_MATH_API`、`DSM_CORE_API`、
  `DSM_SCENE_API`、`DSM_RENDER_API`），在 `DSM_RUNTIME_BUILD` 时展开为 `dllexport`，
  项目模块编译时展开为 `dllimport`，最终统一由 `DSMEngineRuntime.dll` 导出。
- 清理内部头文件上的 `DSM_RUNTIME_API`；内部模块之间的非公共符号不再导出。
- `DSMImGui.dll` 关闭 `WINDOWS_EXPORT_ALL_SYMBOLS`，改为显式导出的 `DSM_IMGUI_API`
  契约；审计 EditorHost 和 DSMEditor 所需符号，不把 ImGui 内部实现自动全部导出。
- 保持 `DSMEditor.dll` 显式导出；项目模块和插件仍各自只导出固定 C 入口。
- 在显式导出完成后，以 Release 配置验证 `/GL`、`/LTCG` 与当前
  `DSMEngineRuntime.dll`/`DSMImGui.dll`/`DSMEditor.dll` 导出、链接时间、PDB 和 staging
  的兼容性。若发现无收益或破坏 Debug/诊断，记录结论并保持可配置关闭；无论是否默认启用，
  都要关闭“未验证”状态并更新技术债。

完成标准：`Engine/Source/Public` 和 `Engine/Source/Private` 不再存在；项目模块的
include 路径中无 `Engine/Source` 全局根；Runtime/ImGui/Editor 导出表只包含事先声明的
公共接口；无内部 C++ 类、EnTT、Assimp、spdlog 泄漏；LTO/显式导出兼容性有明确结论。

### M3：项目 SDK 与组件公共接口

- 定义 `DSMEngineProjectSdk` 允许项目使用的模块集合和公共头文件，至少覆盖：
  - 数学和基础值类型。
  - Logging、Event、Timer、路径等核心服务。
  - Scene、GameObject、ObjectHandle。
  - Engine 提供的 `TransformComponent`、`CameraComponent`、`MeshRenderer`、`Light` 等组件门面。
  - 项目需要的输入、资源、公共渲染管线注册和 Runtime 生命周期入口。
- 定义项目可见的渲染管线扩展接口：项目可以通过公开句柄/接口注册或选择管线工厂，
  不需要包含 `Render`、`RenderCore` 或 `Graphics` 的 Private 头文件，也不直接暴露
  `Renderer`、`RenderGraph` 或 D3D12 内部类型。
- 重构 Scene 公共头：
  - `Scene/Public/` 不包含 `<entt/entt.hpp>`、不暴露 `entt::registry`、
    `m_World`、`m_Registry`、内部 `std::shared_ptr` 所有权布局。
  - 对外使用 `ObjectHandle`/`SceneHandle`、PImpl、非模板导出函数或不透明门面；
    `GameObject` 的组件操作通过 Public 中的类型化包装或类型描述函数实现。
  - 组件门面提供项目可读写的稳定行为，例如 `SetPosition`、`GetTransform`、
    `SetFieldOfView`、启用状态等；底层仍由 `Scene/Private` 中的 EnTT 存储。
- `DSMEngineProjectSdk` 同时提供 SDK include 根和链接配置，确保项目模块只能看到公开
  模块头，不能通过 SDK 反查 Engine 内部源码；内部头文件由模块自身 Private 构建使用。
- `RenderLabModule` 移除对 `DSM_RuntimeLoadProject` 等旧的集中 Runtime 全局函数的直接依赖，
  通过项目 SDK 调用项目生命周期和公共场景/组件接口；项目导出入口和数据格式保持不变。
- 增加公开接口单测和编译门禁：
  - 使用 Public 组件接口创建/查询/修改 `TransformComponent`、`CameraComponent`。
  - 通过公共渲染管线扩展接口注册一个最小项目管线或管线工厂，并由 Engine 成功发现和选择。
  - Public 头文件扫描不能出现 EnTT、内部 registry、第三方类型和拥有所有权的 STL。
  - 项目代码无法引用 Private Scene 内部类。

完成标准：一个项目模块只通过 `DSMEngineProjectSdk` 即可直接使用 Engine 提供的组件和
Scene API；项目可以通过公共扩展接口注册渲染管线且不依赖内部实现；
`DSMEngineRuntime.dll` 不导出 EnTT/内部 Scene 存储类型；现有 RenderLab 场景运行与 Editor
验证保持通过。

### M4：项目模块与外部项目改造收口

- 保持项目模块入口 `DSM_ProjectModule_GetApi` 和生命周期顺序，整理
  `DSMHostServiceTableV1`/后续版本：
  - 只保留 Host 独有的项目路径、runtime manifest、argv、validation flags、日志和
    必要的服务查询能力。
  - 删除将内部 `void* engine` 指针暴露给项目模块的依赖；项目通过公共 SDK 访问 Engine。
  - 采用新版本表时保留明确的 `structSize`/ABI 校验，当前未发布版本不保留无价值兼容层。
- 保持 `.dsmproj`、runtime manifest 和 plugin manifest 单一事实来源；更新 Schema 和
  校验脚本，使项目模块 SDK 版本、engine API、engineBuildId 一致。
- 巩固外部项目支持：
  - `DSM_PROJECT_FILE`、`project` preset、`dsm.ps1` 和 `VerifyModuleGraph.ps1` 接受
    任意目录的 `.dsmproj`。
  - 在 `build/verification/external-project/` 下生成临时外部项目，验证 CMake 配置、
    项目模块/插件构建、runtime manifest、RuntimeHost 与 EditorHost 加载。
  - 项目输出继续写入自身 `Binaries/<Config>[-Capture]`，Engine 输出仍写入
    `Engine/Binaries/<Config>[-Capture]`。
- 项目专属 Editor 功能继续通过 `Plugins/<Name>/*.dsmplugin.json` 的 Editor 插件交付，
  不恢复项目 `main`、项目名 EXE 或独立项目 Editor 模块。
- `RenderLabModule` 和仓库外项目 fixture 必须实际使用公共 Scene/组件和渲染管线扩展接口，
  证明项目模块不再通过内部 include 或私有 Engine 指针获得这些能力。

完成标准：仓库内 RenderLab 与仓库外临时项目的构建/校验/加载全部通过；项目模块不再依赖
内部头文件或直接访问内部 Engine 指针；项目公共渲染管线扩展点有实际使用者和自动验证；
`dsm.ps1` 外部路径行为有自动回归检查。

### M5：插件 ABI 2 与版本化服务表

- 设计并实现下一版插件协议：
  - 插件核心入口为纯 C `DSM_GetPluginApi`，返回 `DSMPluginApiV2`。
  - Host 传入 `DSMPluginContextV2`，提供 `hostContext`、日志、服务查询和基础生命周期
    信息；不再把所有能力集中到一个 `DSMPluginHostServicesV1` 大结构体。
  - 服务通过 `queryService(context, serviceId, minimumVersion, outService)` 按需获取；
    服务表独立版本化，每个表都有 `structSize`、`abiMajor`、`abiMinor`。
  - 第一批服务按当前需求拆分：
    - `dsm.log.v1`
    - `dsm.editor.ui.v1`（当前 text/button/checkbox，保留后续独立版本扩展）
    - `dsm.editor.commands.v1`
    - `dsm.editor.capabilities.v1`
  - Runtime Host 只提供 Runtime 服务集合，EditorHost 提供 Editor 服务集合；服务查询
    遇到未知服务、Host 不匹配或版本不足时返回明确错误码。
  - 保留注册令牌、Host 侧所有权和卸载前泄漏检测；所有注册都必须通过服务回调和令牌
    撤销。
- 将当前 `DSMPluginHostServicesV1`、`DSMPluginApiV1` 升级到 ABI 2；同步更新：
  - `DSMPluginApi` 头文件与 SDK 插件样例。
  - `RenderLabTools`、`Engine/Plugins/SamplePlugin`、插件 fixture 和契约测试。
  - `.dsmplugin.json`、生成的部署 manifest 和 `VerifyModuleGraph.ps1`。
- 不保留未发布的插件 ABI 1 兼容加载路径；在当前仓库内全部消费者升级后，旧版本必须
  被明确拒绝并给出诊断。
- 插件 SDK 继续与 Host 导入库分离：
  - 插件作者只使用 Contracts/Plugin 头文件和 Plugin SDK 头。
  - `DSMEditor.lib`、`DSMImGui.lib`、`DSMEngineRuntime.lib` 不进入插件 SDK include/import。

完成标准：SamplePlugin、RenderLabTools、全部契约 fixture 使用 ABI 2 运行；服务查询/版本/
Host 隔离/失败回滚/令牌泄漏测试通过；插件 DLL 不新增 Engine/Editor/ImGui 链接依赖。

### M6：SDK staging、工具、测试与文档收口

- 更新 `StageSdk.ps1`、`StageRuntimeClosure.ps1`、`VerifySdkSample.ps1` 和所有 CMake
  target，输出并验证：
  - `Sdk/Include/DSM/...`：Contracts 和项目/插件公开头。
  - `Sdk/Schema/...`：外部 Schema。
  - `ImportLibs/...`：只供 Engine 内部/同构建宿主使用的导入库。
  - 插件样例只包含 Contracts/SDK，不链接 Engine/Editor/ImGui 导入库。
- 更新 `AGENTS.md`、`README.md`、`Docs/Verification.md`、`Docs/Guides/VerificationWorkflows.md`、
  `Docs/Architecture/ModuleGraph.md`、`Docs/Architecture/ProjectModuleContract.md`、
  `Docs/Knowledge/DynamicLinking.md` 与 `Engine/Tools/README.md`，明确：
  - 模块 Public/Private 规则。
  - Contracts 目录职责。
  - 项目 SDK 与外部插件 ABI 的区别。
  - 外部项目构建命令和限制。
- 删除旧 `Engine/Source/Public`、`Engine/Source/Private`、旧插件服务表及过期
  RayTracing/GaussianSplatting preset/文档入口；保留旧算法实现仅通过项目 Git 历史恢复的
  现状说明，不重新创建已删除项目目录。
- 更新 `Docs/ExecPlans/TechDebtTracker.md`，把以下事项明确登记为后续：
  - 项目自定义跨 DLL ECS 组件类型系统。
  - 同一 Editor 进程内项目切换。
  - 正式发布打包/Shipping Monolithic。
  - Live Coding/编辑器内模块重编译热重载。
- 在同一技术债表中，把已随本计划完成的以下三条更新为 `completed` 并记录验证证据：
  - 动态链接显式导出与项目 include 收口。
  - 项目公共渲染管线扩展接口。
  - 显式导出后的 LTO/Release 兼容性评估。

完成标准：源码目录、脚本、SDK、测试和文档只描述当前新边界，不再残留旧顶层 Public/Private
或 Unity/Godot/UE 无关示例路径；`dsm.ps1`、`VerifyModuleGraph.ps1`、SDK staging 均使用新
路径并通过。

### M7：完整验证与归档

- 从干净配置执行 `engine`、`renderlab`、`renderlab-capture` 的 Debug/Release 构建。
- Release 验证中检查显式导出与 `/GL`、`/LTCG` 的兼容性结论，确认没有未验证的链接或
  PDB 回归。
- 构建并运行全部 Engine 单元、契约测试、外部项目 fixture 和 SDK 样例。
- 运行 RenderLab RuntimeHost、EditorHost 和插件验证命令。
- 使用 `dumpbin` 检查 Runtime/ImGui/Editor/Host/项目模块/插件导出与依赖。
- 验证项目 fixture 能通过公共 Scene/组件和渲染管线扩展接口工作，且不包含任何模块
  `Private/` 头文件。
- 执行正例/反例 include 编译检查、Public 头文件依赖扫描、PowerShell/JSON 语法检查和
  `git diff --check`。
- 把当前里程碑证据写入本计划，完成后移动到 `Docs/ExecPlans/Completed/`。

完成标准：所有自动检查退出码为 0；人工检查记录项目、场景、入口和观察结果；无未解释的
构建/加载/插件契约风险。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

基础构建：

```powershell
cmake --preset engine
cmake --build --preset engine-debug --parallel 8
cmake --preset renderlab
cmake --build --preset renderlab-debug --parallel 8
cmake --preset renderlab-capture
cmake --build --preset renderlab-capture-debug --parallel 8
```

外部项目与 Host：

```powershell
.\Engine\Tools\dsm.ps1 check <外部项目路径>\<Project>.dsmproj
.\Engine\Tools\dsm.ps1 build <外部项目路径>\<Project>.dsmproj
.\Engine\Tools\dsm.ps1 validate <外部项目路径>\<Project>.dsmproj
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --validate-runtime
.\Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json
```

边界与 SDK：

```powershell
.\Engine\Tools\VerifyModuleGraph.ps1 -ProjectFile Projects\RenderLab\RenderLab.dsmproj
.\Engine\Tools\StageSdk.ps1 -Configuration Debug
.\Engine\Tools\VerifySdkSample.ps1
cmake --build build/cmake/renderlab-capture --config Debug --target PluginContractTests --parallel 8
.\build\verification\plugin-contract\bin\Debug\PluginContractTests.exe
```

导出审计：

```powershell
dumpbin /exports Engine\Binaries\Debug\DSMEngineRuntime.dll
dumpbin /exports Engine\Binaries\Debug\DSMImGui.dll
dumpbin /exports Engine\Binaries\Debug\DSMEditor.dll
dumpbin /exports Projects\RenderLab\Binaries\Debug\RenderLabModule.dll
dumpbin /exports Projects\RenderLab\Binaries\Debug\EditorPlugins\RenderLabTools\RenderLabTools.dll
```

必须检查的负向条件：

- 项目模块包含任何模块 `Private/` 头文件时编译失败。
- 项目模块包含未由 `DSMEngineProjectSdk` 暴露的 Engine 内部头文件时编译失败。
- 插件源码尝试包含 `DSMEditor.h`、ImGui 后端或 Engine 私有头文件时编译失败。
- 公共头文件中不存在 `entt/`、内部 registry 成员、第三方类型或拥有所有权的 STL 容器。
- Runtime 不依赖 `DSMImGui.dll`/`DSMEditor.dll`，外部插件不依赖 Engine/Editor/ImGui 导入库。

### 执行结果（2026-12-24）

- `cmake --preset engine` 与 Debug/Release 构建通过；`renderlab`、`renderlab-capture` 的 Debug/Release
  构建通过。
- `VirtualFileSystemTests`、`SceneBoundsTests`、`ShaderCacheTests`、`RenderGraphCompilerTests`、
  `RenderGraphTests`、`TemporalAATests`、`ImGuiInputTests`、`PluginContractTests` 全部通过。
- `VerifyExternalProject.ps1 -Configuration Debug -Capture` 通过：仓库外项目构建、RuntimeHost、
  EditorHost、公共 Scene/组件/渲染管线接口与负向 Private/未开放 Public include 检查均通过。
- `dsm.ps1 check/build/validate Projects\RenderLab\RenderLab.dsmproj -Configuration Debug` 通过；
  RuntimeHost、EditorHost 和 `RenderLabTools` 插件验证通过。
- `StageSdk.ps1 -Configuration Debug` 与 `VerifySdkSample.ps1` 通过；独立样例不依赖
  `DSMEngineRuntime.dll`、`DSMEditor.dll` 或 `DSMImGui.dll`。
- `dumpbin /exports`：`DSMEngineRuntime.dll` 286、`DSMImGui.dll` 128、`DSMEditor.dll` 11、
  `RenderLabModule.dll` 1、`RenderLabTools.dll` 1、`DSMSamplePlugin.dll` 1；无 `SceneImpl`、`GameObjectImpl`、
  RenderGraph、ShaderCache、EnTT、Assimp、spdlog 或已删除 ImageIo 导出。
- `dumpbin /dependents`：Runtime 不依赖 Editor/ImGui；项目模块只依赖 Runtime；外部插件不依赖
  Runtime/Editor/ImGui。
- 独立验证目录启用 `/GL` 与 `/LTCG` 的 Release-Capture Host 构建成功，显式导出与链接兼容；
  由于链接代码生成时间明显增加且尚无运行收益数据，默认构建保持不启用 LTO，状态已从“未验证”
  更新为“已验证、默认关闭”。

## 进展 (Progress)

- [x] 已读取 `AGENTS.md`、`PLANS.md`、`Docs/Verification.md` 和两份前序已完成计划。
- [x] 已核对当前 CMake 目标、项目/插件入口、生成文件和实际 include 传播结果。
- [x] 已冻结目标方向：模块 Public/Private、Contracts、项目 SDK、插件 ABI 2 服务查询。
- [x] M0：完成导出/include 基线、外部项目边界检查与负向 include fixture。
- [x] M1：完成 Runtime/Editor 模块 `Public/`/`Private/` 布局、模块本地 CMake include 传播与项目 SDK 白名单。
- [x] M2：完成 Contracts 迁移、Runtime/ImGui/Editor 显式导出与 `/WHOLEARCHIVE` 移除。
- [x] M3：完成 `Scene`/`GameObject`/组件公共门面、项目生命周期与公共渲染管线扩展接口。
- [x] M4：完成 RenderLab 与仓库外 fixture 的项目模块改造、Runtime manifest ABI 2 和 Host 加载收口。
- [x] M5：完成插件 ABI 2、`queryService`、版本化服务表、令牌回滚与 Host 隔离测试。
- [x] M6：完成 `Sdk/` 与 `ImportLibs/` 分离、脚本/文档更新和过期目录清理。
- [x] M7：完成 Debug/Release 构建、全部测试、SDK 样例、外部项目、导出/依赖与 LTO 兼容性验证，并归档本计划。

下一步：无。后续工作按 `TechDebtTracker.md` 中的独立事项重新立项。

## 意外与发现 (Surprises & Discoveries)

- 生成后的 `RenderLabModule.vcxproj` 清楚证明项目模块当前实际获得了
  `Engine/Source`、`Engine` 以及 EnTT/JSON/spdlog 等 include 路径，因此“项目只能通过
  `Engine/Source/Public` 使用引擎”目前只是文档意图，不是 CMake 现实。
- `DSM_RUNTIME_API` 不仅在 `Engine/Source/Public` 中出现，也大量出现在 Runtime 内部
  头文件中；OBJECT 目标的 `DSM_RUNTIME_BUILD` 定义使这些内部符号进入 DLL 导出表。
- 外部项目构建入口的短期改动已经存在于当前工作区：`CMakePresets.json` 新增 `project`，
  `DSMProjects.cmake` 接受外部 `DSM_PROJECT_FILE`，`dsm.ps1`/`VerifyModuleGraph.ps1`
  已去掉仓库 `Projects/` 路径限制。这些改动必须保留并纳入正式验证，不得被后续计划覆盖。
- `Engine/Source/Private` 目前只有一个 Pugixml 强制包含文件，删除顶层 Private 不会改变
  模块实现边界，但需要同步修正 `/FI` 路径。
- 机械展平会破坏真实实现边界：`Graphics/Private/D3D12/` 表示独立 RHI 后端，
  `Scene/Private/{Component,Object,Collision}/` 表示场景内部领域分区，均保留。
- 去掉内部导出后，直接链接 Runtime 导入库并同时链接内部静态模块会造成 `LNK2005`；
  内部测试必须只链接被测静态模块闭包、定义 `DSM_RUNTIME_BUILD`，不混入 Runtime DLL。
- 模块卸载前，项目注册并选中的渲染管线回调必须撤销；内置管线切换需先释放旧管线，
  避免 `Shadows` 全进程单实例断言与悬挂回调。

## 决策记录 (Decision Log)

- 决策：模块自己拥有 `Public/` 与 `Private/`，`Public` 作为模块接口所有权边界，而不是
  只在最外层使用一个全局 Public。
  - 原因：让 Scene/Core/Render/Assets 等领域接口归回所属模块，解决集中 Public 的归属
    不清问题，并为项目直接使用 Engine 组件能力提供清晰入口。
- 决策：本轮不新增 `Internal/` 第三层目录；模块只使用 `Public/` 与 `Private/`，Engine
  模块之间可依赖对方 `Public`，是否对项目开放由 `DSMEngineProjectSdk` 白名单控制。
  - 原因：当前没有必须新增第三层可见性才能表达的稳定接口；先保持两层结构简单，未来若
    确实出现“其他 Engine 模块需要、但项目长期不应开放”的接口，再单独评估是否增加
    `Internal/`，避免为假设需求预先扩大目录和 CMake 规则。
- 决策：内部模块仍保持 OBJECT/STATIC 并进入单个 `DSMEngineRuntime.dll`，不为每个逻辑
  模块创建独立 DLL。
  - 原因：当前规模不需要承担大量 C++ DLL ABI、部署和编译链接成本；源码模块边界可以
    在不增加物理 DLL 的情况下建立。
- 决策：跨产品协议和 Schema 从 `Engine/Source/Public/DSM/` 迁移到
  `Engine/Source/Contracts/DSM/`，顶层 `Engine/Source/Private` 移除。
  - 原因：`Public/Private` 已用于模块级接口所有权；顶层目录名称应准确表达项目模块、
    插件、Host 和工具之间的稳定契约。
- 决策：仓库内项目模块使用同构建、版本化 C++ 项目 SDK；外部插件使用纯 C ABI 与版本化
  服务表。
  - 原因：项目模块需要直接使用 Scene/组件等 C++ 能力并可与 Engine 锁步重编译；外部
    插件需要跨工具链和独立部署稳定性，不能被内部 C++ 布局绑定。
- 决策：项目模块仍只导出 `DSM_ProjectModule_GetApi` 并保留 `engineBuildId` 校验；项目
  不拥有进程入口。
  - 原因：保持 Engine-owned Host 和明确的生命周期/版本锁定关系。
- 决策：插件 ABI 采用“固定核心入口 + queryService + 按服务独立版本化表”，废弃单一
  `DSMPluginHostServicesV1` 大结构体。
  - 原因：服务可以按能力独立演进，Runtime/Editor 服务集合分离，避免每次新增能力都
    修改同一个 ABI 结构并破坏旧插件。
- 决策：当前未发布插件 ABI 1 不保留兼容加载路径，统一升级到 ABI 2 并更新仓库内全部
  插件、fixture、manifest 和 SDK 样例。
  - 原因：没有外部发布兼容义务，保留双协议只会增加测试和实现负担，容易让新旧服务表
    语义分叉。
- 决策：项目自定义跨 DLL ECS 组件、同一进程项目切换、Live Coding 和 Shipping
  Monolithic 明确延期，不在本次重构中强行实现。
  - 原因：这些能力依赖项目 SDK、公共组件门面、插件服务表和模块生命周期稳定后再设计；
    当前先解决接口所有权和扩展 ABI 结构问题。
- 决策：当前外部项目构建支持不重新设计为独立 `find_package` 构建，而是保留
  `DSM_PROJECT_FILE`/`project` preset/`dsm.ps1` 并补齐自动验证。
  - 原因：用户已要求先按短期方案简单处理；先保证仓库外 `.dsmproj` 能进入现有 CMake
    图，独立 SDK 构建体系需要单独设计后再立项。
- 决策：只展平没有语义的重复包装目录，不把所有 `Public/Private` 子目录统一清空。
  - 原因：`D3D12`、`Component`、`Object`、`Collision` 等目录表达真实的实现分区，
    保留它们比追求视觉上的一致更重要。
- 决策：Engine 内部静态模块的测试例外采用“只链接被测静态模块闭包”的形式，不再同时
  链接 Runtime DLL。
  - 原因：避免同一公共符号在测试进程中同时来自静态库和导入库，同时保证测试代码能
    访问被测模块的私有实现。

## 结果与复盘 (Outcomes & Retrospective)

本计划已完成。项目代码可以通过 `DSMEngineProjectSdk` 直接包含 `Runtime/Scene/Scene.h`
并使用 `Scene`、`GameObject`、`TransformComponent`、`CameraComponent`、`MeshRenderer`、
`Light` 以及项目渲染管线注册接口；项目生成目标中只传播四个白名单模块的 `Public/`，没有
EnTT、spdlog、Assimp、Render 私有实现或模块 `Private/` 路径。

Runtime、ImGui、Editor、项目模块和插件都已切换到显式导出。插件 ABI 2 使用固定 C 入口、
`queryService` 和版本化服务表，契约测试覆盖版本、Host 隔离、回滚与令牌泄漏。仓库外项目
fixture 表明项目不依赖 `Projects/` 或项目自有 EXE，两个 Host 均可加载同一项目 Runtime 模块。

目录清理遵循“只去无语义包装层”的规则：`Graphics/Private/D3D12/`、`Scene/Private/Component/`、
`Scene/Private/Object/`、`Scene/Private/Collision/` 等边界保留；无用途的旧集中 Public/Private、
`Core/Public/DSMEngineAPI.h` 和无调用者的 ImageIo API 已删除。剩余风险是尚未实现的项目自定义
ECS 组件类型系统、同进程项目切换、插件进程隔离、Live Coding、发布打包和独立 `find_package`
SDK，均已在 `TechDebtTracker.md` 登记，不阻塞本计划关闭。
