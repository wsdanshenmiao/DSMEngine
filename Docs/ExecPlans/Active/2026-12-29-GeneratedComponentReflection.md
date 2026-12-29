# 组件自动反射、序列化与注册

```text
状态：draft | 最后更新：2026-12-29
当前里程碑：计划草案完成，尚未进入实现。
下一步：确认本计划后，从 M1 组件元数据与 ValueCodec 契约开始实施。
阻塞与待确认：无。
最近一次有效验证：尚未执行；仅完成计划。
本轮需要先读的文件：本计划「A 部分」「B 部分」「验证」、`Engine/Source/Runtime/Framework/Public/Ecs/ComponentRegistration.h`、`Engine/Source/Runtime/Project/Private/Serializer/SceneSerializer.cpp`、`Engine/BuildSystem/DSMEngineTargets.cmake`、`Engine/Tools/DSMTools/CMakeLists.txt`。
```

## 摘要 (Summary)

为 DSMEngine 建立构建期组件代码生成系统 `DSMHeaderTool`。组件作者只定义普通 C++
结构并添加少量空标记宏；工具在构建期扫描组件头文件，自动生成字段元数据、
EnTT 类型擦除操作、模块级组件目录、结构化序列化和反序列化代码。

Framework 只负责每个 World 的运行时组件存储；EngineRuntime 负责加载模块目录并把
组件类型安装到所有受管 World；Project 层负责通用场景持久化。项目模块不再为每个
组件手写 `save/load`、稳定类型注册函数或组件验收函数。

本计划覆盖工具、构建系统、Framework、Project、EngineRuntime、内建组件和
`Projects/PBR` 的迁移。完成后，新增一个组件只需要定义结构、添加 `DSM_COMPONENT()`
并包含对应 `.gen.h`，其余注册、序列化和卸载清理全部由生成代码完成。

## 背景 (Context)

- 当前 `DSMFramework` 使用每 World 一个 `entt::registry`，项目自定义组件通过
  `RegisterComponent<T>()` 运行时登记。
- 当前 `ComponentRegistrationOptions` 要求组件作者手写 `save/load` 回调。
  `Projects/PBR/Source/PbrDlssValidationScripts.cpp` 中的
  `DlssValidationMotionData` 因此需要 `EncodeMotionData`、`DecodeMotionData`、
  `RegisterValidationComponent` 和 `ValidateValidationComponent`。
- 当前 `SceneSerializer` 仍硬编码 Transform、Camera、Light 和 MeshRenderer 的序列化
  字段，只把项目组件放进不透明的 `projectComponents` 字符串字段。
- 当前 `ComponentRegistry` 以 `owner + stableName` 计算哈希，但序列化只使用
  `stableName`；不同 owner 注册同名组件会产生数据覆盖或丢失。
- C++23 没有标准成员反射，无法仅通过 `typeid(T)` 得到字段名和成员指针。
- 项目模块是独立 DLL。项目组件类型的构造、析构、EnTT storage 操作和编解码代码必须
  留在项目 DLL 中，并在 DLL 卸载前完成实例销毁和 storage reset。
- 仓库已有 `DSMTool` 宿主工具和 `DSM_BUILD_HOST_TOOLS`/`DSM_HOST_TOOL` 机制；
  新工具应遵循同一构建期工具模型，而不是进入 `DSMEngineRuntime.dll`。

## 范围与完成标准

范围内：

- 新增构建期工具 `DSMHeaderTool` 及 CMake 集成。
- 新增组件标记、字段元数据、通用 `ValueCodec` 和生成的类型擦除操作。
- 模块组件目录、多 World 自动安装、项目卸载和重载。
- 结构化场景序列化，删除 `SceneSerializer` 的具体组件硬编码。
- 内建数据组件和 PBR 项目自定义组件迁移。
- 恢复并扩充组件系统自动化测试。

不在范围内：

- 不实现 UE 规模的 GC、蓝图、网络复制或通用蓝图反射。
- 不实现 C++26 标准反射接入。
- 不生成 Behaviour 生命周期代码；Behaviour 仍使用现有注册和生命周期系统。
- 不把 `EntityLifecycleState`、`BehaviourSet` 等 Framework 私有结构组件暴露为可序列化组件。
- 不为每个组件保留永久兼容的手写 `save/load` 路径。
- 不实现 schema 2 场景兼容读取或专用迁移工具；允许破坏式升级。

完成标准：

- `DSMHeaderTool` 能在构建期生成 `.gen.h`、`.gen.cpp` 和模块组件目录。
- 组件源码中不存在每个组件独立的 `save/load` 实现和注册函数。
- `SceneSerializer` 不包含 Camera、Light、MeshRenderer 或项目组件的具体字段分支。
- 内建组件和 PBR 自定义组件都通过同一生成机制自动注册和往返序列化。
- 多 World、项目 DLL 卸载/重载、非平凡成员析构和结构化场景加载均有自动测试。

---

## A 部分：最终方案说明

### A1. 组件作者写法

组件保持普通 C++ 结构：

```cpp
// Projects/PBR/Source/InventoryData.h
#pragma once

#include "ComponentAnnotations.h"

DSM_COMPONENT()
struct InventoryData
{
    std::string ownerName{};
    std::vector<ItemStack> items{};
    std::unordered_map<std::string, float> cooldowns{};
    std::optional<EquipmentData> equipment{};

    DSM_TRANSIENT()
    uint32_t runtimeCache{};
};

#include "InventoryData.gen.h"
```

规则：

- `DSM_COMPONENT()` 标记可注册的 ECS 数据组件。
- `DSM_VALUE()` 标记需要被递归序列化、但不是 ECS 组件的普通值类型。
- `DSM_TRANSIENT()` 标记不进入持久化数据的成员。
- `DSM_COMPONENT(Fixed)` 表示 GameObject 不能增删该组件。
- `DSM_COMPONENT(ReadOnly)` 表示 GameObject 不能直接写该组件。
- `DSM_COMPONENT(RuntimeOnly)` 表示组件自动注册和反射，但不生成持久化 codec；
  仅用于派生缓存或引擎结构数据。
- 未标注的公开数据成员默认全部序列化。
- 组件必须直接声明在命名空间内；第一阶段只支持无继承、无模板参数、无方法的普通结构体。
- 被标注结构体内部禁止预处理指令和宏调用，成员声明必须是工具可直接解析的 `Type Name`
  或带默认成员初始化的形式。
- `DSM_VALUE` 类型也必须在模块扫描清单中，并在使用它的组件头之前包含自己的 `.gen.h`。
- 对应 `.gen.h` 必须在命名空间外、头文件末尾包含，之后不得再声明类型。
- 生成的 `ComponentMeta<T>` 和 `ComponentTraits<T>` 是稳定名、字段和 GameObject 策略的唯一来源；
  已迁移组件必须删除手写 `ComponentTraits<T>` 特化。
- 默认序列化要求组件可默认构造且字段可写回；不满足该条件的组件必须提供模块内专用
  整组件 `ComponentCodec<T>`，用于构造和移动组件实例。
- 生成的稳定名默认为 `<ownerModuleId>/<完全限定类型名>`，schema 版本从 1 开始。
  类型重命名或迁移通过专用 codec 处理，不保留手动注册表。

### A2. 工具位置与构建位置

`DSMHeaderTool` 是引擎构建工具链的一部分，不是运行时模块：

```text
Engine/Tools/DSMHeaderTool/
├─ CMakeLists.txt
├─ Source/
│  ├─ main.cpp
│  ├─ SourceModel.h
│  ├─ Parser.h
│  ├─ Parser.cpp
│  ├─ Generator.h
│  └─ Generator.cpp
└─ Tests/
   └─ HeaderToolTests.cpp
```

构建规则：

- 工具可执行文件由 `DSM_BUILD_HOST_TOOLS` 构建，并支持交叉编译时显式提供预构建
  `DSMHeaderTool`。
- 新增独立缓存变量 `DSM_HEADER_TOOL` 和解析函数 `dsm_resolve_header_tool()`；
  `DSM_BUILD_HOST_TOOLS=OFF` 时必须同时提供原生 `DSM_HOST_TOOL` 与 `DSM_HEADER_TOOL`。
- 构建集成位于 `Engine/BuildSystem/DSMReflection.cmake`，由根 CMake 引入。
- 新增 CMake 函数 `dsm_enable_component_reflection()`，接收目标、模块 ID 和组件头文件清单。
- 工具版本与生成格式版本由同一个版本号常量校验；项目 SDK 与引擎工具版本不一致时配置失败。
- 外部项目通过 staging SDK 获取 `DSMHeaderTool` 和同一 CMake helper，不依赖内部静态模块 target。

生成文件放在构建中间目录，不放进源码树：

```text
build/cmake/<preset>/generated/reflection/<ModuleTarget>/
├─ InventoryData.gen.h
├─ InventoryData.gen.cpp
├─ PBRModule.registry.gen.h
└─ PBRModule.registry.gen.cpp
```

CMake 负责：

- 将生成目录加入对应目标 include path。
- 对公共组件头文件传播生成目录；项目私有头文件只使用 PRIVATE include。
- 将 `.gen.cpp` 和 `.registry.gen.cpp` 自动加入目标源码。
- 为头文件建立增量依赖；头文件变化才重新生成。
- 生成失败时停止构建，不保留旧的半成品输出。
- 同一模块内生成头文件文件名必须唯一；两个组件头文件基名相同则配置失败。

### A3. 生成文件职责

`<Header>.gen.h`：

- 包含 `ComponentMeta<T>` 特化。
- 声明稳定组件名、schema 版本、字段名、成员指针和瞬态标记。
- 不包含运行时实现，不包含模块注册函数。

`<Header>.gen.cpp`：

- 生成 EnTT `emplace/tryGet/remove/removeAll/resetStorage` 操作。
- 生成基于 `ValueCodec` 的保存、加载和验证函数。
- 生成 `ComponentRuntimeOps` 与 `ComponentSerializationOps` 描述。
- 不手写字段名；全部从 `ComponentMeta<T>` 折叠展开。

`<ModuleTarget>.registry.gen.h/.cpp`：

- 汇总当前模块被扫描到的全部 `DSM_COMPONENT`。
- 提供 `GetGeneratedComponentSchemas()`，返回模块组件描述数组。
- 直接引用每个 `.gen.cpp` 的导出描述，禁止依赖不可靠的静态构造自注册。
- 模块 `RegisterModule` 调用一次生成目录安装入口；`ShutdownModule` 调用对应移除入口并传播结果。
- 模块加载时由 EngineRuntime 安装该数组；模块卸载前由 EngineRuntime 从所有 World 移除。

### A4. 运行时结构

```text
DSMEngineRuntime
├─ RuntimeComponentCatalog
│  ├─ 保存已加载模块的组件元数据和 owner
│  └─ 把持久化 codec 安装/移除事件同步给 Project 层
└─ RuntimeWorlds
   └─ World
      └─ ComponentRegistry
         └─ 保存当前 World 的组件实例与运行时操作
```

职责：

- `RuntimeComponentCatalog` 按模块 owner 保存已加载 schema，不保存组件实例。
- `World` 的 `ComponentRegistry` 仍按 World 隔离，保存该 World 可用的运行时描述和实例计数。
- 安装一个模块目录时，EngineRuntime 把运行时描述安装到所有现有 World；之后创建的 World
  自动获得全部已安装目录。
- Project 层维护 `ComponentSerializationRegistry`，保存持久化 codec 索引，由 EngineRuntime
  在目录安装/移除时更新；Project 不反向依赖 EngineRuntime，SceneSerializer 不直接访问
  Framework 内部 registry。
- `ComponentRegistry` 保持被动存储职责，不得反向调用 EngineRuntime 或 Project；owner 清理由
  EngineRuntime 通过 World/ComponentRegistry 现有入口驱动。
- 每个描述使用普通函数指针保存生成操作，不新增 `std::function` 回调对象。
- 删除组件实例、`resetStorage`、移除 owner 描述和卸载 DLL 严格按此顺序执行。

EngineRuntime 对模块生命周期提供统一入口：

```cpp
bool InstallGeneratedComponentCatalog(
    std::string_view ownerModuleId,
    std::span<const ComponentSchemaDescriptor> schemas);

ModuleUnloadResult RemoveGeneratedComponentCatalog(
    std::string_view ownerModuleId);
```

`InstallGeneratedComponentCatalog` 只允许在 EngineRuntime 帧边界调用；存在运行中或清理中的
World 时返回 false 且不修改任何状态。`RemoveGeneratedComponentCatalog` 在任一 World 仍运行时
返回 `ModuleUnloadResult::Pending` 并保持 DLL 加载，只有全部 World 完成实例清理和 storage
reset 后才返回 `Ready`。项目模块的 `ShutdownModule` 遇到非 Ready 结果必须返回非零值，
不得丢弃返回值。

### A5. 序列化模型

场景文档使用结构化组件数据，不保存不透明字符串。新场景格式升级为
`schemaVersion = 3`：

```json
{
  "schemaVersion": 3,
  "objects": [
    {
      "parent": -1,
      "components": {
        "DSMEngineRuntime/DSM::EntityInfo": {
          "version": 1,
          "fields": {
            "name": "Player",
            "tag": "Untagged",
            "enabled": true
          }
        }
      },
      "behaviours": [
        {
          "type": "pbr.dlss-validation.motion",
          "enabled": true
        }
      ]
    }
  ]
}
```

规则：

- 对象层级使用对象索引 `parent` 表达，`Hierarchy.children` 不写入组件数据。
- `EntityLifecycleState`、`Hierarchy`、`BehaviourSet`、`WorldTransformData` 是引擎结构或
  派生状态，不进入通用持久化目录。
- `EntityInfo`、`LocalTransformData`、Camera、Light、MeshRenderer 和项目自定义数据组件
  全部通过生成的 codec 持久化。
- `ValueCodec<T>` 至少支持基础类型、枚举、`std::string`、`std::vector`、`std::array`、
  `std::map`、`std::unordered_map`、`std::optional`、数学类型、`AssetId` 和带
  `DSM_VALUE()` 的嵌套结构。
- 裸指针、引用、`std::span`、`std::string_view`、`std::shared_ptr`、`std::function`、
  锁和图形资源句柄默认不可序列化；注册生成代码时编译失败。需要持久化的资源关系必须
  使用稳定 ID 或专用 codec。
- 新增字段缺少数据时保留默认成员值；未知旧字段忽略并记录警告；未知组件类型、schema
  版本不兼容或字段解码失败必须在清空现有 World 之前使整次加载失败。
- 持久化组件中的实体关系不得直接保存运行时 `EntityId` 数值；必须保存场景内对象索引或
  稳定引用标识，并在加载阶段重映射到新 World 的 `EntityId`。
- 非平凡成员通过其值类型 codec 构造和解构，禁止按字节复制整个组件。
- 保存顺序具有确定性；无序容器必须由 codec 产生稳定顺序。

### A6. 旧路径迁移

迁移完成后必须删除：

- `ComponentRegistrationOptions::save/load/editor`。
- `ComponentRegistration.h` 中的 `SaveComponentValue`、`ValidateComponentValue`、
  `LoadComponentValue` 和手写 `RegisterComponent<T>` 项目调用路径。
- `PBR` 的 `EncodeMotionData`、`DecodeMotionData`、`RegisterValidationComponent` 和
  `ValidateValidationComponent` 运行时入口。
- `SceneSerializer` 中对 Camera、Light、MeshRenderer 和旧 `projectComponents` 的具体字段分支。
- 接受破坏式升级，不实现 schema 2 兼容读取路径。组件功能稳定后尝试用新格式重新生成
  `Projects/PBR/Content/Scenes/**`；能够生成则更新场景，不能生成则记录原因，不阻塞组件系统交付。

PBR 的 DLSS 场景验收逻辑移动到项目验证工具或测试代码，不留在生产模块组件注册路径。

---

## B 部分：执行约束

以下规则对执行者具有强制效力。无法同时满足时停止并报告，不得自行保留旧实现或降低要求。

### B1. 强制约束

| 编号 | 约束 |
|---|---|
| `GEN-01` | `DSMHeaderTool` 必须是构建期宿主工具，放入 `Engine/Tools/DSMHeaderTool`，不得成为 Runtime 模块或游戏运行依赖。 |
| `GEN-02` | 生成文件只能输出到 CMake 构建目录；禁止写入 `Engine/Source`、`Projects/*/Source` 或提交生成结果。 |
| `GEN-03` | 工具只解析受控组件语法；不得用脆弱正则直接截取字段，也不得静默跳过无法识别的声明。 |
| `GEN-04` | 同一模块一次扫描全部指定头文件，生成模块目录；不得要求每个组件手写静态自注册对象。 |
| `GEN-05` | 生成必须确定性、原子化、无时间戳；输入、排序和输出内容在相同版本下逐字节稳定；同模块生成头文件基名冲突必须失败。 |
| `GEN-06` | 生成代码中的运行时和序列化操作使用普通函数指针；不得把 `std::function` 放入长期组件描述。 |
| `GEN-07` | 生成的稳定类型键必须包含 owner 与完全限定类型名并在当前加载目录内唯一；同名冲突必须失败。 |
| `GEN-08` | 所有生成的 EnTT 操作必须在定义 `T` 的模块中实例化；Framework 不得尝试预生成项目类型。 |
| `GEN-09` | 生成 codec 不得让异常逃逸跨 DLL 的保存、验证或加载入口；所有异常必须转换为失败结果并保留诊断。 |
| `META-01` | `DSM_COMPONENT`、`DSM_VALUE`、`DSM_TRANSIENT` 在 C++ 编译中展开为空；语义由工具解析，不引入运行时字符串解析。 |
| `META-02` | 默认所有未标记 `DSM_TRANSIENT` 的公开数据成员参与序列化；不得为普通组件要求手写字段列表或 `save/load`。 |
| `META-03` | 非平凡成员必须递归通过 `ValueCodec` 编解码；禁止 `memcpy` 组件或成员。 |
| `META-04` | 不可自动持久化的成员必须在生成或编译阶段失败；运行时不得仅以 false 静默跳过。 |
| `META-05` | 被标注结构体必须使用受限声明语法，不得包含预处理分支、宏字段、方法、继承或模板组件；工具无法判断的声明必须失败。 |
| `META-06` | 生成元数据是已迁移组件稳定名、字段和策略的唯一来源；必须删除对应的手写 `ComponentTraits<T>` 特化。 |
| `REG-01` | 组件实例和 storage 仍按 World 隔离；不得建立全局组件实例表或全局可变组件注册表。 |
| `REG-02` | 模块元数据由 EngineRuntime 管理并在模块安装时复制所有权；World 只持有在 DLL 加载期间有效的操作指针。 |
| `REG-03` | 新 World 必须自动获得已加载模块组件目录；模块卸载必须遍历所有 World，并在全部 Ready 后才允许卸载 DLL。 |
| `REG-04` | 项目模块 `ShutdownModule` 必须传播卸载失败；任何 `Pending` 或失败都不得被转换为成功。 |
| `REG-05` | 清理顺序固定为：移除组件实例 → 销毁非平凡成员 → `resetStorage` → 移除运行时/serialization 描述 → 卸载 DLL。 |
| `REG-06` | 目录安装/移除只在 EngineRuntime 帧边界、所有者线程执行；存在运行中或清理中 World 时安装失败、移除返回 Pending；Framework 不得反向依赖 EngineRuntime/Project。 |
| `SER-01` | `SceneSerializer` 不得包含具体业务组件字段分支；只通过序列化目录按稳定类型键读写。 |
| `SER-02` | Framework 不依赖 JSON 库；序列化读写接口由 Project/持久化层实现，Framework 只持有生成 codec 的通用接口。 |
| `SER-03` | 未知组件类型、版本不兼容或字段解码失败必须在清空当前 World 前失败；不得留下半加载 World。 |
| `SER-04` | 资源引用只保存 `AssetId` 或稳定资源 ID；实体引用必须保存场景内对象索引或稳定引用并重映射。禁止保存原始 `EntityId`、`shared_ptr`、裸指针或 D3D12 句柄。 |
| `SER-05` | 场景写入格式使用结构化组件对象；禁止继续把项目组件保存为不透明字符串 payload。 |
| `OLD-01` | 迁移完成后必须删除手写 `save/load`、逐组件注册和 SceneSerializer 硬编码；禁止保留 fallback 或兼容中间层。 |
| `TEST-01` | 必须恢复可构建的 Framework 组件测试目标，并覆盖生成、注册、多 World、卸载、重载和场景往返。 |
| `TEST-02` | 必须包含生成器 golden 测试、非法声明失败测试和不可序列化成员编译失败测试。 |

### B2. 目标文件与职责

新增：

| 文件 | 主要职责 |
|---|---|
| `Engine/Tools/DSMHeaderTool/Source/SourceModel.h` | 描述被扫描模块、组件类型、字段、瞬态标记和诊断。 |
| `Engine/Tools/DSMHeaderTool/Source/Parser.*` | 词法分析、命名空间跟踪、注解与受限结构体字段解析。 |
| `Engine/Tools/DSMHeaderTool/Source/Generator.*` | 生成 `.gen.h/.gen.cpp` 和模块 registry 文件。 |
| `Engine/Tools/DSMHeaderTool/Source/main.cpp` | 命令行、版本检查、诊断输出和原子写出。 |
| `Engine/Tools/DSMHeaderTool/Tests/HeaderToolTests.cpp` | 解析、生成、确定性和失败诊断测试。 |
| `Engine/BuildSystem/DSMReflection.cmake` | 解析 `DSMHeaderTool`、调用工具、加入生成源码和 include path、维护依赖。 |
| `Engine/Source/Runtime/Framework/Public/Common/ComponentAnnotations.h` | 定义空标记宏和生成器识别约定。 |
| `Engine/Source/Runtime/Framework/Public/Common/ComponentMeta.h` | 定义 `ComponentField`、`ComponentMeta<T>` 和字段遍历。 |
| `Engine/Source/Runtime/Framework/Public/Common/ValueCodec.h` | 定义 `SerializationReader/Writer` 与递归值 codec。 |
| `Engine/Source/Runtime/Framework/Public/Ecs/GeneratedComponent.h` | 定义生成描述、运行时操作、序列化操作和目录接口。 |
| `Engine/Source/Runtime/Project/Public/ComponentSerialization.h` | 暴露 Project 层组件序列化目录查询。 |
| `Engine/Source/Runtime/Project/Private/ComponentSerializationRegistry.*` | 按稳定类型键管理生成 codec，供 SceneSerializer 使用。 |

修改：

| 文件 | 必须发生的行为变化 |
|---|---|
| `Engine/BuildSystem/Root.cmake` | 构建并解析 `DSMHeaderTool`，交叉编译支持显式宿主工具路径，根构建自动引入反射 helper。 |
| `Engine/BuildSystem/DSMProjects.cmake` | 项目模块启用反射生成，宿主工具依赖加入目标，SDK 工具版本校验。 |
| `Engine/Source/Runtime/Framework/CMakeLists.txt` | 为内建组件启用反射生成并传播公共生成 include 路径。 |
| `Engine/Source/Runtime/Framework/Public/Ecs/ComponentRegistration.h` | 删除手写序列化回调、逐组件注册和旧项目持久化入口。 |
| `Engine/Source/Runtime/Framework/Private/Ecs/ComponentRegistration.cpp` | 删除对应旧实现，仅保留生成目录安装所需的底层入口。 |
| `Engine/Source/Runtime/Framework/Private/Ecs/ComponentRegistry.*` | 接收完整组件 schema；稳定键唯一校验；保持被动接口，由 EngineRuntime 调用 owner 清理。 |
| `Engine/Source/Runtime/Framework/Private/Ecs/EcsState.cpp` | 内建组件使用生成描述，不再手写 `MakeComponentRegistrationDescriptor` 列表。 |
| `Engine/Source/Runtime/EngineRuntime/Private/RuntimeWorlds.*` | 保存已加载模块目录；安装、移除时遍历多个 World；新 World 自动接收目录。 |
| `Engine/Source/Runtime/EngineRuntime/Public/ProjectRuntime.h` | 暴露生成的组件目录安装/移除 API 及稳定结果类型。 |
| `Engine/Source/Runtime/EngineRuntime/Private/ProjectRuntime.cpp` | 提供生成目录安装/移除 API，保持 `UnloadProjectModule` 的 Pending/Ready 约定。 |
| `Engine/Source/Runtime/Project/Private/Serializer/SceneSerializer.cpp` | 删除具体组件分支，按序列化目录读写结构化组件；失败前完成全量验证。 |
| `Engine/Tools/DSMTools/src/Commands.cpp` | 扩展 `stage-sdk`，部署 `DSMHeaderTool`、反射 CMake helper 和版本元数据。 |
| `Engine/Tools/DSMTools/src/SelfTest.cpp` | 更新 SDK staging 断言和工具版本/产物检查。 |
| `Projects/PBR/Source/PbrValidationComponent.h` | 删除手写组件策略；改为 `DSM_COMPONENT()` 和生成稳定元数据。 |
| `Projects/PBR/Source/PbrDlssValidationScripts.cpp` | 声明 `DSM_COMPONENT`；删除手写编解码、组件注册和运行时验收函数。 |
| `Projects/PBR/Source/PBRModule.cpp` | 使用生成的模块目录安装/移除；`ShutdownModule` 传播卸载结果。 |

### B3. 实施里程碑

#### M1：元数据与 ValueCodec

工作：

1. 新建 `ComponentAnnotations.h`、`ComponentMeta.h`、`ValueCodec.h`。
2. 实现基础、字符串、容器、optional、枚举、数学类型、AssetId 和嵌套 `DSM_VALUE` codec。
3. 定义 `ComponentRuntimeOps`、`ComponentSerializationOps`、`ComponentSchemaDescriptor` 和整组件 `ComponentCodec<T>` 扩展点。
4. 增加编译期 `SerializableField<T>` 检查，禁止默认支持指针、shared_ptr、函数对象、锁和未映射的裸 `EntityId` 持久化。
5. 明确生成 codec 的异常边界，跨 DLL 的保存/验证/加载入口只返回结果，不传播异常。

完成判据：独立编译测试能对平凡类型、`std::string`、`std::vector`、map、optional 和嵌套值类型生成编解码；不支持字段产生清晰编译错误。

#### M2：DSMHeaderTool

工作：

1. 实现受限解析器，支持多命名空间、多个类型、模板字段类型、默认成员初始化器和 `DSM_TRANSIENT`，拒绝预处理分支和宏字段。
2. 支持 `DSM_COMPONENT` 的 `Fixed`、`ReadOnly`、`RuntimeOnly` 标记以及 `DSM_VALUE`。
3. 生成字段元数据、运行时操作、序列化操作和模块 registry 文件。
4. 实现 golden 测试、失败诊断测试、重复类型/稳定键测试、头文件基名冲突测试和确定性输出测试。
5. 对方法、继承、访问控制复杂体、位域等第一阶段不支持语法明确报错。

完成判据：`DSMHeaderTool` 对测试模块输出可通过 MSVC 编译的生成文件，重复运行时输出一致，非法输入不以退出码 0 结束；生成头文件只能在被解析头文件末尾包含。

#### M3：CMake 与项目 SDK 集成

工作：

1. 新增 `DSMReflection.cmake` 和 `dsm_enable_component_reflection()`。
2. 将工具接入根构建、PBR preset 和交叉编译 `DSM_HOST_TOOL`/`DSM_HEADER_TOOL` 双工具解析。
3. 为 Framework 和项目模块自动加入生成源码、生成 include path 和构建依赖。
4. 增加受控测试开关，使 `DSMHeaderToolTests` 和 `DSMFrameworkTests` 可由 CTest 发现。
5. 扩展 `DSMTool stage-sdk`，将 `DSMHeaderTool`、`DSMReflection.cmake` 和版本信息写入 SDK staging，并更新 `sdk.json` 断言。

完成判据：PBRModule 的一条测试组件头能自动生成并编译；修改该头只触发工具和 PBRModule 的必要重建；外部项目不直接依赖 `DSMFramework` target；staged SDK 中包含匹配版本的生成工具和 CMake helper。

#### M4：EngineRuntime 目录与多 World 注册

工作：

1. 增加模块组件目录的安装与移除接口。
2. World 创建时安装所有已加载目录；目录安装时同步到所有现存 World。
3. 移除模块时清理全部 World 的组件实例、计数和 storage；忙时返回 Pending，全部清理完成后返回 Ready。
4. 修复模块 `ShutdownModule` 丢弃卸载结果的问题，未 Ready 时禁止卸载 DLL。
5. 增加多 World、后创建 World、重载和重复安装测试。

完成判据：项目模块在一个或多个 World 中都能自动获得组件类型；DLL 卸载前所有非平凡成员均已析构，未 Ready 时宿主保留 DLL。

#### M5：Project 结构化序列化

工作：

1. 实现 `ComponentSerializationRegistry`。
2. 将场景文档升级为 schema 3 的结构化组件对象。
3. 删除 `SceneSerializer` 对 Camera、Light、MeshRenderer 和旧 `projectComponents` 的硬编码。
4. 加载前完成全部组件类型、版本和字段验证；失败时当前 World 保持不变。
5. 提供稳定字段顺序、未知字段警告规则和默认值兼容规则。
6. 不实现 schema 2 兼容读取或专用迁移路径。
7. 对持久化实体引用使用场景对象索引或稳定引用，并在加载阶段重映射。

完成判据：仅通过序列化目录即可完整保存/加载内建组件和项目组件；没有具体组件类型分支；错误文档不会清空已有场景。

#### M6：迁移内建组件与 PBR

工作：

1. 为 `EntityInfo`、`LocalTransformData`、Camera、Light、MeshRenderer 添加 `DSM_COMPONENT` 和生成 codec。
2. 将 `Hierarchy`、`WorldTransformData` 标记为结构/派生 RuntimeOnly 数据，不进入通用持久化。
3. 将 `DlssValidationMotionData` 改为 `DSM_COMPONENT()`，删除手写编解码和注册函数。
4. 将 DLSS 场景验收迁到项目验证工具/测试。
5. 组件功能稳定后尝试用新格式重新生成 `Projects/PBR/Content/Scenes/**` 并验证可加载场景；
   无法重新生成的旧场景记录原因，不作为功能交付阻塞项。

完成判据：PBR 项目组件自动注册；DLSS 场景保存、清空、重加载后对象、内建组件、Behaviour 和 `DlssValidationMotionData` 全部恢复，移动行为连续两帧仍有效。

#### M7：删除旧路径与完整验证

工作：

1. 删除 `ComponentRegistrationOptions` 回调、手写项目注册 API 和旧序列化入口。
2. 恢复 `Engine/Source/Runtime/Framework/Tests` 并加入生成组件测试目标。
3. 完成 Debug/Release、Engine/PBR、Host、validate、smoke 和卸载重载验证。
4. 更新受影响的架构文档和技术债状态。

完成判据：全计划验证矩阵通过，仓库中不存在逐组件 `save/load`、`RegisterValidationComponent` 或 `SceneSerializer` 类型特判。

## 验证 (Validation)

自动验证：

```powershell
cmake --preset engine -DDSM_BUILD_TESTS=ON
cmake --build --preset engine-debug --target DSMHeaderTool DSMHeaderToolTests
ctest --test-dir build/cmake/engine -C Debug --output-on-failure -R "DSMHeaderTool"

cmake --preset pbr -DDSM_BUILD_TESTS=ON
cmake --build --preset pbr-debug
cmake --build --preset pbr-release

cmake --build --preset engine-debug --target DSMFrameworkTests
ctest --test-dir build/cmake/engine -C Debug --output-on-failure -R "DSMFramework"

python Engine\Tools\dsm.py validate Projects\PBR\PBR.dsmproj
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json --validate-runtime
.\Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json
```

必须覆盖：

- 生成器：多命名空间、多个结构体、模板字段类型、默认初始化、瞬态字段、非法声明、重复稳定键和确定性输出。
- 编译期：平凡类型、字符串、vector、map、optional、枚举、数学类型、AssetId、嵌套 `DSM_VALUE`；不可序列化成员必须编译失败。
- 运行时：自动注册、重复安装拒绝、新 World 自动获得目录、多 World 独立存储、卸载 Pending→Ready、DLL 重载。
- 生命周期：含 `std::string/vector/map` 的项目组件在 DLL 卸载前析构，禁止悬空析构函数调用。
- 序列化：结构化 JSON 往返、缺失字段默认值、未知字段警告、未知类型/坏字段在清空前失败。
- PBR：DLSS 场景中的内建组件、Behaviour 和项目自定义组件完整往返，移动 Behavior 在加载后和往返后均继续执行。
- 构建边界：项目只通过 `DSMEngineProjectSdk`/`DSMEngineRuntime` 接入，不直接依赖 `DSMFramework`；生成工具不进入游戏运行闭包。

人工检查：

- 源码组件头中不存在手写字段列表、`save/load` 或逐组件注册函数。
- 生成文件只出现在构建目录。
- `SceneSerializer.cpp` 不包含具体 Camera/Light/MeshRenderer 字段名。
- `ShutdownModule` 不会在卸载结果为 Pending 时返回 0。

## 进展 (Progress)

- [x] 完成方案比较并选定构建期代码生成方案。
- [x] 完成 ExecPlan 草案。
- [ ] M1：元数据与 ValueCodec。
- [ ] M2：DSMHeaderTool。
- [ ] M3：CMake 与项目 SDK 集成。
- [ ] M4：EngineRuntime 目录与多 World 注册。
- [ ] M5：Project 结构化序列化。
- [ ] M6：迁移内建组件与 PBR。
- [ ] M7：删除旧路径与完整验证。

## 意外与发现 (Surprises & Discoveries)

待实施过程中补充。已知实施风险：

- MSVC 多配置构建要求生成头文件跨配置共享，生成目录不能包含 Debug/Release 子目录。
- 公共组件头包含 `.gen.h` 时，生成 include 路径必须进入对应模块的公共 include 导出，否则项目 SDK 无法编译。
- 项目 DLL 中生成的析构和 codec 函数指针必须保持到全部组件实例和 storage 清理完成。
- 生成器若只做文本匹配而不做结构体边界和字段解析，会错误处理模板逗号、注释和方法，必须使用受限词法/结构解析。
- `sdk.json` 当前未记录宿主工具；接入 staged SDK 时必须同步提高 SDK manifest 版本并校验工具/生成格式版本。

## 决策记录 (Decision Log)

- 使用构建期 `DSMHeaderTool`，不采用字段列表宏作为最终组件 API。
- 第一版使用受限解析器，不引入完整 Clang 工具链；生成代码由 MSVC 最终做类型检查。
- 生成文件放在构建目录，采用 UE `.generated.h` 的虚拟 include 模式，但不复制 UE 的 GC/蓝图体系。
- 交叉编译分别解析 `DSM_HOST_TOOL` 与 `DSM_HEADER_TOOL`；staged SDK 同时部署生成工具和 CMake helper，并记录生成格式版本。
- 组件元数据按模块管理，组件实例和 EnTT storage 仍按 World 隔离。
- 生成代码使用普通函数指针和确定性模块目录，不使用静态构造自注册。
- Component schema 包含 owner 与完全限定类型名，消除跨模块同名组件的序列化冲突。
- 生成的 `ComponentMeta<T>`/`ComponentTraits<T>` 是已迁移组件的唯一元数据来源，手写策略特化在迁移后删除。
- Framework 不依赖 JSON；Project 层负责持久化格式，SceneSerializer 不识别具体组件类型。
- 场景格式升级为 schema 3，接受破坏式升级；不实现 schema 2 兼容读取或专用迁移工具，功能完成后尝试重新生成仓库场景。
- 持久化实体引用使用场景内对象索引或稳定引用并加载时重映射，禁止保存运行时 `EntityId`。
- 非平凡成员通过递归 `ValueCodec` 构造和解构，禁止按字节复制组件。
- 项目 DLL 卸载前必须清理实例、storage、描述和 codec；未 Ready 时宿主不得卸载 DLL。

## 结果与复盘 (Outcomes & Retrospective)

待实施完成后填写实际变更、验证证据、剩余风险和后续建议。
