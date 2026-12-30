状态：completed | 最后更新：2026-12-24
当前里程碑：M3 完成
下一步：无
阻塞与待确认：无
最近一次有效验证：2026-12-24 Debug/Release 定向构建、SceneBoundsTests、RenderLab 验证和外部项目 SDK 验证通过
本轮需要先读的文件：Engine/Source/Runtime/Scene/Public/GameObject.h、Engine/Source/Runtime/Scene/Public/Component/ComponentHandle.h、Engine/Source/Runtime/Scene/Private/Component/ComponentRegistry.cpp

# 模板化场景组件架构

## 摘要 (Summary)

将 `GameObject` 上按组件类型重复的查询和增删函数改为四个模板方法，同时保持 EnTT、组件实现类型和场景存储完全位于 `DSMEngineRuntime.dll` 私有层。组件类型使用显式稳定 ID，公共组件类作为轻量值句柄，跨 DLL 只传递不透明句柄和稳定 ID。

同时让场景、对象和组件句柄具备实例失效语义：对象销毁后旧对象句柄不能指向后续复用实体槽位创建的新对象，组件删除后旧组件句柄也不能指向重新添加的组件。此次不实现项目自定义组件、公开 ECS 视图、反射框架或把场景序列化改成通用类型擦除系统。

完成后，项目代码可写：

```cpp
CameraComponent camera = object.GetComponent<CameraComponent>();
GameObject found = scene.FindFirstObjectWithComponent<CameraComponent>();
```

## 背景 (Context)

- `Engine/Source/Runtime/Scene/Public/GameObject.h` 当前包含 Transform、Camera、MeshRenderer 和 Light 的 16 个具体方法，每增加一种组件都要修改该文件。
- 公共组件类只是 `(SceneHandle, ObjectHandle)` 轻量包装，实际 EnTT 存储和 `*Impl` 类型在 `Engine/Source/Runtime/Scene/Private/`。
- `ObjectHandle` 当前由 EnTT 实体编号换算，实体编号被 EnTT 复用后，旧句柄可能解析到新对象。
- 组件包装当前不含组件实例身份，删除并重新添加同类型组件后，旧包装会重新变为有效。
- 公共模板不能导出模板实例；模板留在头文件，调用 `DSMEngineRuntime.dll` 导出的非模板分派函数即可保持 ABI 边界。

## 实施计划 (Implementation Plan)

### M1 公共组件契约与模板接口

- 在 `Engine/Source/Runtime/Scene/Public/Component/` 增加稳定 `ComponentTypeId` 和公共 `ComponentHandle` 值类型。
- 为 `TransformComponent`、`CameraComponent`、`MeshRenderer`、`Light` 声明不可变的显式类型 ID，并把内部状态改为包含场景、对象和组件实例身份的公共句柄；具体访问函数仍是组件自身的显式导出 API。
- 在 `GameObject` 上提供 `HasComponent<T>`、`GetComponent<T>`、`AddComponent<T>`、`RemoveComponent<T>`；模板只转发至 Scene 私有导出分派函数。
- 将 `Scene::FindFirstObjectWithComponent` 改为模板，删除 `SceneComponentType` 枚举。
- 成功后公共头不再出现具体组件的逐项方法，外部项目仍只包含 `Scene` 公共头即可使用模板。

### M2 私有类型表与实例身份

- 在 `Engine/Source/Runtime/Scene/Private/Component/` 增加显式组件操作表，用类型 ID 映射到内部 `*Impl` 的存在、添加和删除操作；不使用静态自注册、RTTI 哈希或地址。
- 为场景分配注册表级不透明句柄，避免 `SceneImpl*` 地址复用使旧场景句柄复活。
- 为每个 `GameObjectImpl` 分配进程内单调递增的公共对象句柄，并维护场景内句柄到对象的解析表；销毁对象时删除映射，EnTT 复用槽位或其他场景创建对象都不会复用旧句柄。
- 为每个对象的组件实例分配单调递增身份；组件删除或替换后旧身份永久失效。公共组件 API 每次解析同时检查对象、组件类型、当前实例身份和内部组件存在性。
- 保持内部 `GameObjectImpl::AddComponent<T>` 模板供 Scene、Project、EditorRuntime 使用，并在公共组件类型添加、删除、替换时同步实例身份。
- Camera 添加时补齐其依赖的 Transform，Camera 内部不再长期缓存可能因 EnTT 存储重分配而失效的 Transform 指针。

### M3 调用点、文档与测试

- 更新 Editor 组件面板、EditorViewport、RenderLab 项目验证模块以及外部项目 SDK fixture，统一使用模板接口。
- 在 `Engine/Tests/Unit/SceneBounds/SceneBoundsTests.cpp` 增加公共 Scene 门面验证：组件增删、组件句柄在删除重加后失效、对象销毁后旧对象句柄失效、场景复制后旧句柄不指向副本对象。
- 更新 `Docs/Architecture/ModuleGraph.md`，记录稳定组件 ID、模板公共入口和私有存储边界。
- 搜索源码、测试和文档，删除旧方法名和 `SceneComponentType` 的残留引用。

## 验证 (Validation)

工作目录为仓库根目录。

1. 定向构建 Runtime 与 Host：

```powershell
cmake --preset engine
cmake --build build/cmake/engine --config Debug --target DSMEngineRuntime DSMEngineHost DSMEditorHost SceneBoundsTests
```

2. 运行 Scene 单元测试：

```powershell
.\build\verification\scene-bounds\Debug\SceneBoundsTests.exe
```

3. 配置并构建 RenderLab 相关目标：

```powershell
cmake --preset renderlab
cmake --build build/cmake/renderlab --config Debug --target RenderLabModule RenderLabTools DSMEditor
```

4. 运行 Release 定向构建与场景测试，检查不同优化配置下的导出和模板调用：

```powershell
cmake --build build/cmake/engine --config Release --target DSMEngineRuntime DSMEngineHost DSMEditorHost SceneBoundsTests
.\build\verification\scene-bounds\Release\SceneBoundsTests.exe
cmake --build build/cmake/renderlab --config Release --target RenderLabModule RenderLabTools DSMEditor
```

5. 运行外部项目 SDK 验证，覆盖独立编译的项目 DLL 使用模板公共接口：

```powershell
.\Engine\Tests\Integration\VerifyExternalProject.ps1 -Configuration Debug
```

6. 运行 RenderLab 项目检查、构建和验证：

```powershell
.\Engine\Tools\dsm.ps1 check Projects\RenderLab\RenderLab.dsmproj
.\Engine\Tools\dsm.ps1 build Projects\RenderLab\RenderLab.dsmproj
.\Engine\Tools\dsm.ps1 validate Projects\RenderLab\RenderLab.dsmproj
```

7. 检查文档和残留引用：

```powershell
git diff --check
rg -n "SceneComponentType|HasTransformComponent|GetTransformComponent|AddTransformComponent|RemoveTransformComponent" Engine Projects Docs/Architecture Docs/Guides README.md --glob '!Engine/Source/ThirdParty/**'
```

新文件尚未进入 Git 索引，因此另对本次修改的 25 个文件执行显式行尾空白和文件末尾换行检查。

实际结果：上述检查均通过，旧接口搜索无命中，组件和对象失效语义由 `SceneBoundsTests` 覆盖。

## 进展 (Progress)

- 2026-12-24：完成 M1，公共组件改用固定类型 ID、值句柄和 GameObject/Scene 模板接口。
- 2026-12-24：完成 M2，加入显式私有组件操作表、场景/对象/组件实例失效语义，并消除 Camera 缓存悬空 Transform 指针。
- 2026-12-24：完成 M3 的 Editor、RenderLab、外部项目 fixture 和 Scene 单元测试修改；Engine 定向构建与 `SceneBoundsTests` 通过。
- 2026-12-24：Debug 与 Release 的 `DSMEngineRuntime`、`DSMEngineHost`、`DSMEditorHost`、RenderLabModule、RenderLabTools、DSMEditor 构建通过；Debug 与 Release `SceneBoundsTests` 通过。
- 2026-12-24：Debug RenderLab `check/build/validate`、Release RenderLab `validate` 和 `VerifyExternalProject.ps1 -Configuration Debug` 通过。
- 2026-12-24：`git diff --check`、新文件显式空白检查和旧 Scene API 残留搜索通过。

## 意外与发现 (Surprises & Discoveries)

- Camera 当前在构造时缓存 `TransformComponentImpl*`，而 EnTT 组件池扩容和 Transform 删除会使该指针失效；模板化添加需要同时消除这个隐患。
- Release 首次验证时 Engine 内建 `DSMSamplePlugin` 尚未以 Release 配置构建；补建后 Release RenderLab 验证通过，不涉及源码修改。

## 决策记录 (Decision Log)

- 采用对象式公共接口和 ECS 私有存储，不把 EnTT 或内部组件类型导出给项目和编辑器。
- `GetComponent<T>()` 返回轻量值句柄而不是内部指针或引用；不存在时返回 `IsValid() == false` 的空句柄。
- 类型身份使用源码中固定的显式数值，运行时操作按显式表查找，不使用 RTTI 哈希、静态变量地址或编译顺序。
- 场景和对象公共句柄使用进程内单调分配的不透明值，组件实例身份使用场景内单调分配值；槽位复用或其他场景创建对象都不会命中旧句柄。
- 自定义项目组件和通用反射继续延期，本次只建立后续可复用的类型分派与身份边界。
- 组件序列化、复制规则和 Editor 属性面板仍按具体组件维护；本次消除的是 `GameObject` 和对象查询对组件清单的依赖。

## 结果与复盘 (Outcomes & Retrospective)

公共场景 API 已恢复为模板化组件访问。项目模块和仓库外独立编译的模块均能使用 `GetComponent<T>`、`AddComponent<T>`、`RemoveComponent<T>` 与 `FindFirstObjectWithComponent<T>`，不需要包含 Scene 私有头或链接内部静态模块。

运行证据位于 `.tmp/verification/scene-components/`，包括 Engine/RenderLab Debug 与 Release 构建日志、RenderLab 验证输出和外部项目验证日志。没有已知功能阻塞；项目自定义组件、通用反射与自动化复制/序列化登记仍是明确延期项。
