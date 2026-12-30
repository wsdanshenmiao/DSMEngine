# Boost.PFR 组件反射、序列化与自动注册

```text
状态：completed | 最后更新：2026-12-29
当前里程碑：M1-M6 已完成，Debug/Release 与 RenderLab schema 3 验证通过。
下一步：如后续需要，可补充更多负向编译用例和同时多 World 的压力场景。
阻塞与待确认：无。
最近一次有效验证：Debug/Release 构建通过；DSMFrameworkTests、DSMEngineRuntimeSchemaTests、DSMTool self-test 和 SDK staging 通过；RenderLab schema 3 validate、round-trip、5 帧 smoke 与 Editor headless 验证通过。
本轮需要先读的文件：本计划「A 部分」「B 部分」「验证」、`Engine/Source/Runtime/Framework/Public/Ecs/ComponentRegistration.h`、`Engine/Source/Runtime/Project/Private/Serializer/SceneSerializer.cpp`、`Engine/BuildSystem/DSMEngineTargets.cmake`、`Engine/BuildSystem/DSMProjects.cmake`。
```

## 摘要 (Summary)

使用 Boost.PFR 作为 DSMEngine 的编译期聚合字段反射库。组件保持普通 C++ 聚合数据结构，
不需要 `DSM_COMPONENT()`、字段宏、`.gen.h` 或外部 C++ 解析工具。

每个组件在自己的实现文件中通过 `DSM_REGISTER_COMPONENT(Type, LocalName)` 注册自己。
注册只写入 EngineRuntime 私有的模块组件目录，不直接操作 World。EngineRuntime 在模块安装时
把目录安装到所有受管 World，在模块卸载前清理所有组件实例、非平凡成员和 EnTT storage。

Framework 提供基于 Boost.PFR 的通用组件编解码器和 `ValueCodec<T>` 字段类型扩展接口。
Project 层通过 Framework 的 `ComponentSchemaAccess` 查询 World 的组件 schema 并调用通用
保存/验证/加载函数，`SceneSerializer` 不再包含 Camera、Light、MeshRenderer 或项目组件的
具体字段分支。

本计划不允许公开的整组件 `ComponentCodec<T>` 逃生口。非聚合组件在编译期拒绝，项目组件
必须保持公开数据、默认构造、无继承和普通非虚方法的形态。字段类型通过 `ValueCodec<T>`
扩展。

## 背景 (Context)

- 当前 `DSMFramework` 使用每 World 一个 `entt::registry`，项目组件通过
  `RegisterComponent<T>()` 运行时登记。
- 当前 `ComponentRegistrationOptions` 要求项目组件手写 `save/load` 回调，
  `DlssValidationMotionData` 因此需要 `EncodeMotionData`、`DecodeMotionData`、
  `RegisterValidationComponent` 和 `ValidateValidationComponent`。
- 当前 `SceneSerializer` 仍硬编码 Transform、Camera、Light、MeshRenderer 的字段，
  项目组件则保存为不透明字符串。
- C++23 没有标准成员反射。独立验证确认 Boost.PFR 1.93.0 可在当前 MSVC/C++23 工具链上
  遍历聚合字段、取得字段名、支持非平凡字段、普通成员函数和具体模板实例。
- 项目模块是独立 DLL。组件类型擦除操作、非平凡成员析构和序列化 codec 必须留在项目 DLL 中，
  并在 DLL 卸载前完成实例销毁和 storage reset。
- 仓库已有 `DSMEngineProjectSdk`、模块 ID 和动态项目模块加载/卸载流程。反射库应作为
  header-only 第三方依赖进入 SDK include path，不引入独立工具。

## 范围与完成标准

范围内：

- 固定并引入 Boost.PFR 1.93.0 头文件和许可证。
- 新增 `EngineBoostPfr` 接口 target 及项目 SDK 头文件传播。
- 实现 `ValueCodec<T>`、PFR 通用字段遍历和组件自动注册。
- 实现模块组件目录、多 World 自动安装、项目 DLL 卸载和重载。
- 实现 Project 层结构化组件序列化，删除 `SceneSerializer` 的类型硬编码。
- 迁移内建数据组件和 RenderLab 自定义组件。
- 恢复并扩充组件系统自动化测试。

不在范围内：

- 不实现 `DSM_COMPONENT()`、`DSM_VALUE()`、`DSM_TRANSIENT()` 或字段标记宏。
- 不实现 `DSMHeaderTool`、`.gen.h`、`.gen.cpp` 或生成源码目录。
- 不引入 Clang AST/LibTooling。
- 不引入 Boost.Serialization 或完整 Boost。
- 不提供公开的整组件 `ComponentCodec<T>` 逃生口。
- 不支持组件继承、私有/受保护字段、用户自定义构造函数、虚函数和运行时模板实例自动发现。
- 不实现 schema 2 场景兼容读取或专用迁移工具；允许破坏式升级。

完成标准：

- 组件源码中只有普通数据结构、普通成员函数和一行 `DSM_REGISTER_COMPONENT`。
- 组件源码中没有 `save/load`、稳定类型注册函数或验收函数。
- Boost.PFR 字段名在 MSVC/C++23 下稳定可用，字段值通过 `ValueCodec<T>` 递归保存和加载。
- `SceneSerializer` 不包含具体业务组件字段分支。
- 内建组件、RenderLab 自定义组件、多 World、DLL 卸载/重载均有自动验证。
- 非聚合组件在编译期得到清晰错误，不会静默退化或跳过序列化。

---

## A 部分：最终方案说明

### A1. 组件作者写法

组件保持普通 C++ 聚合数据：

```cpp
namespace Gameplay
{
    struct InventoryData
    {
        std::string ownerName{};
        std::vector<ItemStack> items{};
        std::unordered_map<std::string, float> cooldowns{};
        std::optional<EquipmentData> equipment{};

        bool IsEmpty() const
        {
            return items.empty();
        }

        void AddItem(ItemStack item)
        {
            items.push_back(std::move(item));
        }
    };
}
```

组件在自己的实现文件中注册：

```cpp
// InventoryData.cpp
#include "InventoryData.h"

DSM_REGISTER_COMPONENT(
    InventoryData,
    "inventory");
```

规则只有以下几条：

- 组件是公开字段、默认构造的聚合类型。
- 可以写普通非虚成员函数；方法自动被 PFR 忽略。
- 所有公开非静态数据字段默认参与序列化。
- 静态成员自动忽略。
- 不支持组件继承、私有/受保护字段、用户自定义构造函数和虚函数。
- 具体模板实例可以注册，例如 `DSM_REGISTER_COMPONENT(ValueBox<int>, "game.value-box.int")`；
  每个实例必须单独登记，PFR 不负责发现模板实例。
- 特殊字段编码通过 `ValueCodec<T>` 完成，不提供整组件 codec。
- `DSM_REGISTER_COMPONENT` 放在组件所属模块的 `.cpp` 中，不放在会被多个 DLL 公共包含的头文件里。

组件本体与字段类型必须是两个独立层次：

- `DSM_REGISTER_COMPONENT<T>` 的 PFR 聚合、公开字段和默认构造约束针对组件类型 `T`，
  不要求每个字段类型 `U` 也是 PFR 聚合。
- 字段类型 `U` 可以是继承类型、私有字段类型、带自定义构造函数的类型或模板特化类型，
  只要 `ValueCodec<U>` 或 ADL 函数能完成值编解码，并且组件 `T` 仍满足默认构造。
- 字段类型 `U` 如果是公开字段聚合，自动走 PFR 递归；否则必须走 `ValueCodec<U>`/ADL。
- 如果字段类型 `U` 没有默认构造函数，并且按值作为组件字段，组件 `T` 将不再默认可构造，
  当前默认方案不支持这种字段；不能通过普通 `std::optional<U>` 的通用 codec 绕过该限制。
- 字段类型使用 `ValueCodec`/ADL 不等于允许整组件 `ComponentCodec<T>`；组件本身仍然只使用
  Boost.PFR 自动反射。

### A2. 反射和字段 codec

`ValueCodec<T>` 负责单个字段值的双向转换，不负责组件整体生命周期或 World 注册。
默认实现使用 concepts 分类，不逐个列举 STL 容器：

- 算术类型按 bool/整数/浮点处理；
- 枚举按底层整数处理；
- 字符串类型按 string 处理；
- `OptionalLike` 按 null 或值递归处理；
- `MapLike` 按键值对递归处理；
- `SequenceLike` 按数组递归处理；
- 公开字段聚合类型通过 Boost.PFR 遍历；
- 显式 ADL 适配优先于默认分类。

核心声明：

```cpp
namespace DSM
{
    class SerializationValue final
    {
    public:
        static SerializationValue Null();
        static SerializationValue Boolean(bool value);
        static SerializationValue Integer(std::int64_t value);
        static SerializationValue Floating(double value);
        static SerializationValue String(std::string value);
        static SerializationValue Array(
            std::vector<SerializationValue> values);
        static SerializationValue Object(
            std::vector<std::pair<std::string, SerializationValue>> fields);
    };

    template <typename T>
    struct ValueCodec
    {
        static bool Encode(
            const T& value,
            SerializationValue& output);

        static bool Decode(
            const SerializationValue& input,
            T& output);
    };
}
```

自定义值类型优先通过类型所属命名空间中的 ADL 函数扩展：

```cpp
namespace Gameplay
{
    DSM::SerializationValue dsm_serialize_value(
        const WeaponId& value);

    bool dsm_deserialize_value(
        const DSM::SerializationValue& input,
        WeaponId& output);
}
```

公开字段聚合类型不需要 ADL 函数，直接由 PFR 递归处理。只有在类型不是聚合、需要
特殊文本格式、特殊验证或第三方不透明类型时才增加 ADL 适配；不再为每个标准容器提供
单独 `ValueCodec` 特化。

ADL 函数必须和值类型声明同时可见，并在实例化组件反射/序列化之前完成声明；通常放在
该值类型的头文件中。

ADL 探测必须显式写入接口约束：

```cpp
template <typename T>
concept HasAdlValueCodec =
    requires(
        const T& value,
        const SerializationValue& input,
        T& output)
    {
        {
            dsm_serialize_value(value)
        } -> std::same_as<SerializationValue>;

        {
            dsm_deserialize_value(input, output)
        } -> std::same_as<bool>;
    };
```

默认类别 concept：

```cpp
template <typename T>
concept ArithmeticLike =
    std::is_arithmetic_v<std::remove_cvref_t<T>>;

template <typename T>
concept EnumLike =
    std::is_enum_v<std::remove_cvref_t<T>>;

template <typename T>
concept StringLike =
    std::same_as<std::remove_cvref_t<T>, std::string>;

template <typename T>
concept OptionalLike =
    requires(const T& value)
    {
        typename T::value_type;
        value.has_value();
        *value;
    };

template <typename T>
concept MapLike =
    requires
    {
        typename T::key_type;
        typename T::mapped_type;
    }
    && std::ranges::input_range<T>;

template <typename T>
concept SequenceLike =
    std::ranges::input_range<T>
    && !StringLike<T>
    && !MapLike<T>
    && !OptionalLike<T>;

template <typename T>
concept PfrAggregateLike =
    std::is_aggregate_v<std::remove_cvref_t<T>>
    && requires
    {
        boost::pfr::tuple_size_v<std::remove_cvref_t<T>>;
        boost::pfr::names_as_array<std::remove_cvref_t<T>>();
    };
```

`ValueCodec<T>` 是公开的值类型入口；内部分发不采用一条不断增长的 `if constexpr`
链，而使用引擎内部的 tag dispatch。tag 是空结构体类型，不是运行时对象：

```cpp
struct AdlValueTag {};
struct ArithmeticValueTag {};
struct EnumValueTag {};
struct StringValueTag {};
struct OptionalValueTag {};
struct MapValueTag {};
struct SequenceValueTag {};
struct AggregateValueTag {};
```

类别由 concept 判断，selector 通过优先级重载选出唯一的 tag：

```cpp
template <unsigned N>
struct Priority : Priority<N - 1> {};

template <>
struct Priority<0> {};

template <typename T>
    requires HasAdlValueCodec<T>
AdlValueTag SelectValueCodecTag(Priority<8>);

template <typename T>
    requires ArithmeticLike<T>
ArithmeticValueTag SelectValueCodecTag(Priority<7>);

template <typename T>
    requires EnumLike<T>
EnumValueTag SelectValueCodecTag(Priority<6>);

template <typename T>
    requires StringLike<T>
StringValueTag SelectValueCodecTag(Priority<5>);

template <typename T>
    requires OptionalLike<T>
OptionalValueTag SelectValueCodecTag(Priority<4>);

template <typename T>
    requires MapLike<T>
MapValueTag SelectValueCodecTag(Priority<3>);

template <typename T>
    requires SequenceLike<T>
SequenceValueTag SelectValueCodecTag(Priority<2>);

template <typename T>
    requires PfrAggregateLike<T>
AggregateValueTag SelectValueCodecTag(Priority<1>);

template <typename T>
struct ValueCodecSelector
{
    using Tag = decltype(
        SelectValueCodecTag<T>(Priority<8>{}));
};
```

优先级只用于编译期类别选择，不是运行时失败重试：

```text
显式 ValueCodec<T> 特化（直接替代主模板，优先于 selector）
→ ADL 自定义格式（8）
→ 算术（7）
→ 枚举（6）
→ 字符串（5）
→ optional（4）
→ map（3）
→ sequence（2）
→ PFR 聚合（1）
```

`ValueCodec<T>` 只做转发，具体实现按 `ValueCodecImpl<Tag, T>` 分文件/分类特化：

```cpp
template <typename Tag, typename T>
struct ValueCodecImpl;

template <typename T>
struct ValueCodec
{
    static bool Encode(
        const T& value,
        SerializationValue& output)
    {
        using Tag = typename ValueCodecSelector<T>::Tag;
        return ValueCodecImpl<Tag, T>::Encode(value, output);
    }

    static bool Decode(
        const SerializationValue& input,
        T& output)
    {
        using Tag = typename ValueCodecSelector<T>::Tag;
        return ValueCodecImpl<Tag, T>::Decode(input, output);
    }
};
```

必须存在以下实现类别：

```text
ValueCodecImpl<AdlValueTag, T>
ValueCodecImpl<ArithmeticValueTag, T>
ValueCodecImpl<EnumValueTag, T>
ValueCodecImpl<StringValueTag, T>
ValueCodecImpl<OptionalValueTag, T>
ValueCodecImpl<MapValueTag, T>
ValueCodecImpl<SequenceValueTag, T>
ValueCodecImpl<AggregateValueTag, T>
```

各自只实现自己的 Encode/Decode 逻辑。例如 `SequenceValueTag` 遍历元素并递归调用 `ValueCodec<Element>`，`AggregateValueTag` 使用 Boost.PFR 遍历公开字段，`AdlValueTag` 调用 `dsm_serialize_value`/`dsm_deserialize_value`。

`SequenceValueCodec` 不得假设所有 range 都支持 `clear()`/`push_back()`。内部必须用
`SequenceContainerTraits<T>` 区分可扩容序列和固定大小序列（如 `std::array`）：前者清空后追加，
后者先校验数组长度再按迭代器写回。

`ValueCodecSelector<T>` 是引擎内部封闭分类，新增引擎内置类别需要增加 tag、selector
优先级规则和对应 `ValueCodecImpl` 特化；项目值类型通过 ADL 扩展，不需要修改引擎核心
分发。第三方类型无法添加 ADL 时，才使用显式 `ValueCodec<T>` 特化作为字段值 fallback；
这不是整组件级 codec。若类别 concept 存在重叠，必须通过优先级或互斥 concept 解决，
不得依赖声明顺序或产生运行时重试。

禁止自动序列化：

- 裸指针、引用、`std::span`、`std::string_view`；
- `std::shared_ptr`、运行时 `unique_ptr`；
- `std::function`、互斥锁、线程对象；
- D3D12/平台资源句柄；
- 未经过场景映射的原始 `EntityId`。

组件资源使用 `AssetId` 或稳定资源 ID；实体关系使用场景内对象索引或稳定引用，并在加载时
重映射。

`DSM_REGISTER_COMPONENT` 编译期检查：

```text
std::is_aggregate_v<T>
std::is_default_constructible_v<T>
没有继承、私有数据、虚函数和用户自定义构造函数
所有公开字段满足 ValueCodec 约束
```

不满足时直接编译失败，不能静默跳过字段或回退到手写组件 codec。

Boost.PFR 和 `ValueCodec` 是字段与持久化信息的唯一来源。现有 `ComponentTraits<T>` 如保留，
只用于编译期 GameObject 可读/可写/可增删策略，不得再携带字段名、组件身份或序列化规则。

### A3. 逐组件自注册

`DSM_REGISTER_COMPONENT(Type, LocalName)` 在当前翻译单元生成一个轻量注册对象：

```cpp
AutoComponentRegistrar<Type>{
    ownerModuleId,
    LocalName};
```

`ownerModuleId` 由 CMake 为模块注入的编译定义提供，不在每个组件中重复填写。注册对象只做
一件事：通过 `DSM::ComponentRegistration::Detail::RegisterComponentSchema` 把
`ComponentSchemaDescriptor` 写入 EngineRuntime 私有的 `ComponentSchemaCatalog` 元数据目录。

组件的完整身份是二元组：

```text
(ownerModuleId, localName)
```

- `ownerModuleId` 是模块在运行和场景存档中的稳定身份，同一 EngineRuntime 中不能同时存在
  两个 owner 相同的模块；不能直接使用可能随目标改名的构建目标名充当持久化身份。
- `localName` 只要求在同一 owner 内唯一；不同 owner 可以注册相同 `localName`。
- 运行目录、World 安装和场景读写都按完整二元组识别组件，不要求 `localName` 在模块之间全局唯一。

它不执行：

- 不直接访问 World；
- 不创建组件实例；
- 不注册 Behaviour；
- 不在静态初始化阶段运行组件逻辑。

注册对象使用函数局部静态目录避免跨翻译单元静态初始化顺序问题。组件元数据目录只保存：

```text
ownerModuleId
localName
ComponentTypeId
PFR 序列化/验证函数指针
EnTT 类型擦除操作指针
```

项目模块的所有 `.cpp` 直接编译进项目 DLL，因此组件的注册对象作为 DLL 静态初始化对象被
保留。CMake 集成测试必须覆盖 Debug/Release 下注册对象不被链接器裁剪。若未来目标改为
静态库闭包，必须增加明确的链接保留锚点。

同一 owner 内出现重复 `localName` 或把同一组件类型重复登记成多个名称时，会按 owner 记录
为模块加载错误；不同 owner 使用相同 `localName` 是合法情况。EngineRuntime 在安装目录前按
`(ownerModuleId, localName)` 排序，保证与翻译单元静态初始化顺序无关。

### A3.1 核心接口和类

公开头文件定义组件描述、注册宏和跨 DLL 注册入口；`ComponentSchemaCatalog` 属于 EngineRuntime
私有实现，不进入项目可见头文件：

所有由项目 DLL 调用的非模板入口必须使用 `DSM_RUNTIME_API` 导出。
长期保存的描述统一使用拥有字符串的 `ComponentSchemaDescriptor`；目录、World 和查询结果
都不保存指向其他对象或项目 DLL 字符串的视图。

```cpp
namespace DSM { class ComponentRegistry; }

namespace DSM::ComponentRegistration
{
struct ComponentRuntimeOps
{
    void* (*emplace)(
        void* registry,
        uint32_t entity,
        void* value,
        bool replace){};
    void* (*tryGet)(
        void* registry,
        uint32_t entity) noexcept {};
    bool (*remove)(
        void* registry,
        uint32_t entity){};
    uint32_t (*destroyStorage)(void* registry){};
};

struct ComponentPersistenceOps
{
    bool (*encode)(
        const void* component,
        SerializationValue& output){};
    bool (*validate)(
        const SerializationValue& input){};
    bool (*decodeAndEmplace)(
        void* registry,
        uint32_t entity,
        const SerializationValue& input,
        bool replace){};
};
}
```

`decodeAndEmplace` 只是 `ComponentRegistry` 内部使用的加载回调，SceneSerializer 和公开桥接
函数不得直接调用它。所有加载固定经过：

```text
LoadComponentValue
→ ComponentRegistry::Load
→ decodeAndEmplace
```

普通增删和加载由 `ComponentRegistry` 统一进入组件 storage；不维护单独的 `liveCount` 或
owner 实例计数。需要实例数量时直接读取 EnTT storage，`destroyStorage` 在清理前读取真实
数量并作为诊断结果返回。

```cpp
namespace DSM::ComponentRegistration
{
struct ComponentSchemaDescriptor final
{
public:
    ComponentTypeId id{};
    std::string ownerModuleId{};
    std::string localName{};

    ComponentSchemaDescriptor(
        ComponentTypeId componentType,
        std::string owner,
        std::string local,
        ComponentRuntimeOps runtime,
        ComponentPersistenceOps persistence);

private:
    friend class ::DSM::ComponentRegistry;

    ComponentRuntimeOps runtimeOps{};
    ComponentPersistenceOps persistenceOps{};
};
}
```

`MakeComponentSchema<T>` 从 `string_view` 参数构造描述时创建自己的 `std::string`。
`RegisterComponentSchema` 和目录的 `Register` 都按值接收描述，Runtime 使用移动把描述保存到
目录，不进行第二次字符串复制：

```cpp
DSM_RUNTIME_API ComponentSchemaRegistrationResult
RegisterComponentSchema(ComponentSchemaDescriptor descriptor);

ComponentSchemaRegistrationResult Register(
    ComponentSchemaDescriptor descriptor);
```

目录保存的描述拥有自己的字符串；`std::vector` 排序或扩容时移动描述，字符串内容随记录
正确移动，不存在指向记录自身的长期视图。World 调用 `InstallSchema` 时再复制一份拥有型
描述，因此 World 不引用目录元素。`GetComponentSchemas(world)` 返回的描述视图只在对应
schema 仍安装于该 World 且其集合未变化时有效。

运行操作和持久化操作只供 `ComponentRegistry` 内部使用，不通过公开查询返回给 Project。

`destroyStorage` 由组件模块模板生成：先统计当前 storage 中的实例数，再调用
`registry.reset(type_hash<T>())` 销毁所有非平凡成员和 storage，最后返回销毁数量用于诊断。
不再保留独立的 `removeAll` 和 `resetStorage` 两个操作。

组件和目录接口：

```cpp
namespace DSM::ComponentRegistration
{
enum class ComponentSchemaRegistrationResult : uint8_t
{
    Ok,
    InvalidOwner,
    InvalidLocalName,
    DuplicateLocalName,
    DuplicateType
};

namespace Detail
{
    // 由 DSMEngineRuntime.dll 导出；项目 DLL 通过注册宏调用，不直接接触目录对象。
    DSM_RUNTIME_API ComponentSchemaRegistrationResult RegisterComponentSchema(
        ComponentSchemaDescriptor descriptor);

    template <typename T>
    ComponentSchemaDescriptor MakeComponentSchema(
        std::string_view ownerModuleId,
        std::string_view localName);

    template <typename T>
    class AutoComponentRegistrar final
    {
    public:
        explicit AutoComponentRegistrar(std::string_view localName);
    };
}
}

// Project/Editor 通过引擎侧桥接访问 World 的通用组件数据，
// 不直接接触 ComponentRegistry 或 entt::registry 存储细节。
std::span<const ComponentSchemaDescriptor>
GetComponentSchemas(WorldHandle world);

bool SaveComponentValue(
    WorldHandle world,
    EntityId entity,
    ComponentTypeId type,
    SerializationValue& output);

bool ValidateComponentValue(
    WorldHandle world,
    ComponentTypeId type,
    const SerializationValue& input);

bool LoadComponentValue(
    WorldHandle world,
    EntityId entity,
    ComponentTypeId type,
    const SerializationValue& input,
    bool replace);
```

EngineRuntime 私有的目录接口：

```cpp
namespace DSM::ComponentRegistration
{
class ComponentSchemaCatalog final
{
public:
    ComponentSchemaRegistrationResult Register(
        ComponentSchemaDescriptor descriptor);
    std::span<const ComponentSchemaDescriptor> GetOwnerSchemas(
        std::string_view ownerModuleId) const;
    bool RemoveOwner(std::string_view ownerModuleId);
};
}
```

目录内部为每个 owner 保存组件描述和第一个注册错误 `firstError`；错误发生时同时保存失败名称
用于诊断。第一次失败后记录不再被覆盖，该 owner 不能通过激活。

`GetOwnerSchemas`、注册错误和 `RemoveOwner` 只供 EngineRuntime 内部生命周期管理使用，
不作为项目可见的查询接口。每 World 运行时存储接口：

```cpp
class ComponentRegistry final
{
public:
    bool InstallSchema(
        ComponentSchemaDescriptor descriptor);

    uint32_t DestroyOwnerStorage(
        entt::registry& registry,
        std::string_view ownerModuleId);

    void* Emplace(
        entt::registry& registry,
        EntityId entity,
        std::type_index type,
        void* value,
        bool replace);
    void* TryGet(
        entt::registry& registry,
        EntityId entity,
        std::type_index type) noexcept;
    bool Load(
        entt::registry& registry,
        EntityId entity,
        ComponentTypeId type,
        const SerializationValue& input,
        bool replace);
    bool Remove(
        entt::registry& registry,
        EntityId entity,
        std::type_index type);
};
```

EngineRuntime 私有的 Installer 接口：

```cpp
enum class ComponentOwnerActivationResult : uint8_t
{
    Ok,
    RegistrationFailed,
    OwnerAlreadyActive,
    WorldBusy,
    WorldInstallFailed
};

struct ComponentOwnerActivationOutcome
{
    ComponentOwnerActivationResult result{
        ComponentOwnerActivationResult::Ok};
    ComponentSchemaRegistrationResult registrationError{
        ComponentSchemaRegistrationResult::Ok};
};

class ComponentSchemaInstaller final
{
public:
    ComponentOwnerActivationOutcome ActivateOwner(
        std::string_view ownerModuleId);

    ModuleUnloadResult RemoveOwner(
        std::string_view ownerModuleId);
};
```

`ActivateOwner` 先检查 owner 是否已经激活，再检查目录记录的注册错误，最后检查各 World
是否可以安装。存在注册错误时返回 `RegistrationFailed` 和具体 `registrationError`，不向任何
World 安装描述。没有注册组件的模块仍可正常激活为空 owner。

`ComponentSchemaInstaller` 不提供 `GetOwnerStatus`、`HasOwnerError` 等外部查询接口。Host 只需
根据 `ActivateOwner` 结果决定继续加载还是回滚；失败名称留在 Runtime 内部用于诊断。

EngineRuntime 提供给 Host 的生命周期入口直接转发 Installer：

```cpp
ComponentOwnerActivationOutcome ActivateComponentOwner(
    std::string_view ownerModuleId);
ModuleUnloadResult RemoveComponentOwner(
    std::string_view ownerModuleId);
```

`DSM_REGISTER_COMPONENT` 只调用 `DSM::ComponentRegistration::Detail::MakeComponentSchema<T>` 和
`DSM::ComponentRegistration::Detail::RegisterComponentSchema`。它不直接操作目录类、
`ComponentRegistry` 或 World。

`SceneSerializer` 通过 `GetComponentSchemas(world)` 和 `SaveComponentValue`、
`ValidateComponentValue`、`LoadComponentValue` 访问 World 组件；不再维护 Project 侧的第二份
组件 schema 目录。

### A4. 运行时目录与多 World

```text
DSMEngineRuntime
├─ ComponentSchemaCatalog
│  └─ 保存模块元数据和每个 owner 的首个注册错误
├─ ComponentSchemaInstaller
│  ├─ 通过 EngineRuntime 私有目录读取 owner 描述
│  ├─ 记录已激活 owner，并把目录错误转成激活结果
│  └─ 根据各 World 的实时状态执行安装和移除
└─ RuntimeWorlds
   └─ World
      └─ ComponentRegistry
         └─ 保存当前 World 的组件实例与运行时操作
```

职责：

- EngineRuntime 私有的 `ComponentSchemaCatalog` 只保存模块元数据和首个注册错误，不保存组件
  实例，也不保存 owner 是否已激活；`ComponentSchemaInstaller` 记录当前激活的 owner ID，
  并根据目录和 World 的实时状态执行激活和卸载。
- EngineRuntime 在模块激活时把 owner 的运行时描述安装到所有现有 World；之后创建的 World
  自动获得全部已生效目录。
- Project 不再保存第二份组件 schema 目录；`SceneSerializer` 直接通过 `ComponentSchemaAccess`
  查询目标 World，并按需要调用保存/验证/加载桥接函数。
- `ComponentRegistry` 保持被动接口，不调用 EngineRuntime 或 Project；普通增删和加载都经过它
  进入 storage，不另外保存实例计数。owner 清理由 EngineRuntime 通过 World 入口驱动，
  `DestroyOwnerStorage` 直接清理并返回 storage 中的真实实例数用于诊断。
- 所有描述使用普通函数指针，不使用 `std::function` 回调对象。
- 清理顺序固定为：`destroyStorage` 销毁组件实例和非平凡成员并移除 storage → 移除元数据/codec
  描述 → 卸载 DLL。是否允许卸载只取决于各 World 的实时运行状态和清理是否完成，不读取
  缓存计数或预期销毁数量。

模块目录 API：

```cpp
ComponentOwnerActivationOutcome ActivateComponentOwner(
    std::string_view ownerModuleId);
ModuleUnloadResult RemoveComponentOwner(std::string_view ownerModuleId);
```

`ActivateComponentOwner` 只允许在 EngineRuntime 帧边界调用；存在运行中或清理中 World 时返回
`WorldBusy` 且不修改状态。注册阶段有错误时返回 `RegistrationFailed` 和具体错误码，不安装
任何组件。安装过程中某一 World 失败时，已完成的安装必须回滚并返回 `WorldInstallFailed`，
不能把 owner 标记为已激活。`RemoveComponentOwner` 在任一 World 仍运行时返回
`ModuleUnloadResult::Pending` 并保持 DLL 加载；全部 World Ready 后才返回 `Ready`。

项目模块静态注册产生的目录在 `RegisterModule` 前可用。Host 在模块加载后调
`ActivateComponentOwner`；激活成功后才继续模块初始化和启动。激活返回 `RegistrationFailed`
时，Host 不调用模块初始化，先用 `RemoveComponentOwner` 清除尚未安装的临时目录记录，再卸载
DLL；此时没有组件进入 World，清理返回 `Ready`。正常卸载时，在模块卸载前先完成
`RemoveComponentOwner`，再调用模块
`ShutdownModule`，最后释放 DLL。项目模块不得丢弃 Pending/失败结果。
模块加载、Startup 或 Validate 失败时，Host 必须回滚该 owner 的目录、World 安装和
Project 序列化描述，避免失败模块留下悬空函数指针。

### A5. 场景序列化

场景文档升级为 schema 3：

```json
{
  "schemaVersion": 3,
  "objects": [
    {
      "parent": -1,
      "components": [
        {
          "type": {
            "ownerModuleId": "DSMEngineRuntime",
            "localName": "EntityInfo"
          },
          "fields": {
            "name": "Player",
            "tag": "Untagged",
            "enabled": true
          }
        },
        {
          "type": {
            "ownerModuleId": "com.example.gameplay",
            "localName": "inventory"
          },
          "fields": {
            "ownerName": "Player",
            "items": [
              {
                "id": "iron_sword",
                "count": 1
              }
            ],
            "cooldowns": {
              "dash": 2.5
            },
            "equipment": null
          }
        }
      ],
      "behaviours": [
        {
          "type": "renderlab.dlss-validation.motion",
          "enabled": true
        }
      ]
    }
  ]
}
```

规则：

- 所有公开非静态数据字段通过 PFR 字段名和 `ValueCodec` 保存。
- 对象层级使用对象索引 `parent` 表达，`Hierarchy.children` 不进入组件数据。
- `EntityInfo`、`LocalTransformData`、Camera、Light、MeshRenderer 和项目自定义聚合组件
  全部通过统一 codec 持久化。
- `EntityLifecycleState`、`Hierarchy`、`BehaviourSet`、`WorldTransformData` 是结构或派生
  状态，不进入持久化目录。
- `Behaviour` 仍使用现有稳定类型名和启用状态保存，不走 PFR。
- 每个组件条目必须同时保存 `ownerModuleId` 与 `localName`；不得只保存 `localName`，
  也不得把仅在当前进程中有效的 `ComponentTypeId` 写入场景。
- 字段缺少时保留默认成员值；未知字段忽略并记录警告；未知组件或字段解码失败必须在清空当前
  World 之前使整次加载失败。
- 当前组件条目不保存组件级版本。增加字段依靠默认值兼容，删除字段依靠忽略未知字段兼容；
  类型或语义的破坏性变化直接加载失败，以后有真实迁移需求时再设计迁移版本。
- 非平凡成员通过 `ValueCodec` 构造和解构，禁止按字节复制整个组件。
- 组件按 `(ownerModuleId, localName)` 排序；字段和容器键也产生确定顺序，无序容器由
  `ValueCodec` 排序。
- 不接受 schema 2 兼容读取。功能稳定后尝试用 schema 3 重新生成
  `Projects/RenderLab/Content/Scenes/**`；不能生成则记录原因，不阻塞交付。

### A6. 依赖和目录布局

固定引入 Boost.PFR 1.93.0，只复制头文件和许可证到：

```text
Engine/Source/ThirdParty/boost/pfr/
├─ include/boost/pfr/...
└─ LICENSE_1_0.txt
```

新增 `EngineBoostPfr` INTERFACE target，传播 include path；`DSMFramework` 和
`DSMEngineProjectSdk` 都链接该 target。项目 SDK staging 必须复制 PFR 头和许可证。

新增/修改的主要文件：

```text
Engine/Source/Runtime/Framework/Public/Common/
├─ SerializationValue.h
├─ ValueCodec.h
└─ ComponentReflection.h
Engine/Source/Runtime/Framework/Public/Ecs/
├─ ComponentRegistration.h
└─ ComponentSchemaAccess.h
Engine/Source/Runtime/Framework/Private/Ecs/
└─ ComponentRegistry.*
Engine/Source/Runtime/EngineRuntime/Private/
├─ ComponentSchemaCatalog.*
├─ ComponentSchemaInstaller.*
└─ RuntimeWorlds.*
```

`DSM_REGISTER_COMPONENT` 放在 `ComponentRegistration.h`，由 PFR/ValueCodec 模板实例化具体
描述；不需要生成代码。`RegisterComponentSchema` 由 EngineRuntime 的实现文件定义并导出，
项目 DLL 只通过该函数提交注册；完整目录类和生命周期接口均留在引擎内部。

### A7. 旧路径迁移

迁移完成后必须删除：

- `ComponentRegistrationOptions::save/load/editor`。
- `ComponentRegistration.h` 中手写 `SaveComponentValue`、`ValidateComponentValue`、
  `LoadComponentValue` 项目调用路径和逐组件注册接口。
- `RenderLab` 的 `EncodeMotionData`、`DecodeMotionData`、`RegisterValidationComponent` 和
  `ValidateValidationComponent` 运行时入口。
- `SceneSerializer` 对 Camera、Light、MeshRenderer 和旧 `projectComponents` 的具体字段分支。
- 旧 schema 2 读取路径；不保留长期兼容层。

RenderLab 的 DLSS 场景验收移动到项目验证工具或测试代码，不留在生产模块注册路径。

---

## B 部分：执行约束

### B1. 强制约束

| 编号 | 约束 |
|---|---|
| `PFR-01` | 固定使用 Boost.PFR 1.93.0 头文件；禁止引入 Boost.Serialization 或完整 Boost。 |
| `PFR-02` | Boost.PFR 只用于聚合字段遍历和字段名；不得作为运行时组件实例存储或查询层。 |
| `PFR-03` | 组件必须通过 Boost.PFR 反射能力检查、`std::is_aggregate_v<T>` 和默认可构造检查；PFR 无法取得字段名或存在基类时必须编译失败，不得仅以 `std::is_aggregate_v` 放行。 |
| `PFR-04` | 普通非虚成员函数允许；组件本体 T 的继承、私有/受保护字段、用户自定义构造函数、虚函数不支持。字段类型 U 的上述特征可由 `ValueCodec<U>`/ADL 适配，但不得把这种适配升级为整组件 codec。 |
| `PFR-05` | 具体模板实例必须逐个注册；不得声称 PFR 能自动发现模板实例。 |
| `PFR-06` | 所有公开字段都必须有可用 `ValueCodec`；PFR 聚合字段自动递归，非 PFR 字段类型通过 `ValueCodec<U>`/ADL 适配；不可序列化字段必须编译失败，不得静默跳过。 |
| `PFR-06A` | 按值字段类型必须可默认构造；否则组件 T 失去默认构造条件，当前方案必须拒绝，不得依赖普通 `std::optional<U>` 通用 codec 绕过。 |
| `PFR-07` | `ValueCodec<T>` 必须通过内部空结构体 tag、`Priority<N>` selector 和 `ValueCodecImpl<Tag,T>` 处理算术、枚举、字符串、optional、map、sequence 和聚合；优先级顺序必须固定且只在编译期选择，不得用长 `if constexpr` 链、运行时失败重试或逐个 STL 容器特化。 |
| `PFR-08` | 普通聚合值类型不得被要求编写 ADL 或整组件 codec；仅特殊值类型通过类型所属命名空间的 ADL 函数扩展格式。 |
| `META-01` | 不存在 `DSM_COMPONENT`、字段列表宏、`.gen.h` 或外部源码解析器。 |
| `META-02` | 每个组件通过自己的 `.cpp` 中的 `DSM_REGISTER_COMPONENT` 登记 `localName` 和 owner；不得集中维护模块组件清单。 |
| `META-03` | `ownerModuleId` 来自 CMake 注入的稳定模块 ID；组件注册文件不得重复硬编码或伪造其他 owner。owner 身份不得依附于可能改名的构建目标名。 |
| `META-04` | 组件注册对象只登记元数据，不访问 World、不创建组件实例、不执行 Behaviour 或业务逻辑；不得依赖静态析构函数反向注销目录。 |
| `META-05` | 静态注册对象必须在项目 DLL 的 Debug/Release 构建中保留；若改为静态库闭包必须增加链接保留方案和测试。 |
| `META-06` | Boost.PFR 和 `ValueCodec` 是组件字段与持久化规则的唯一来源；`ComponentTraits<T>` 仅允许保留 GameObject 访问策略，不得重复字段或序列化信息。 |
| `REG-01` | 组件实例和 storage 仍按 World 隔离；不得建立全局组件实例表。 |
| `REG-02` | `ComponentSchemaDescriptor` 使用 `std::string` 拥有模块名和局部名；注册入口按值接收并由目录移动保存，World 通过 `InstallSchema` 复制自己的描述，不引用目录元素。`ComponentSchemaInstaller` 统一控制激活、安装和移除；World 只持有 DLL 加载期间有效的操作指针。 |
| `REG-02A` | 组件完整身份固定为 `(ownerModuleId, localName)`；`localName` 只在同一 owner 内唯一，不同 owner 可以使用相同 `localName`。同一 owner 中出现 `DuplicateLocalName` 时拒绝该 owner 激活；不得恢复跨模块的扁平全局名称限制。 |
| `REG-03` | 新 World 自动获得已激活目录；模块卸载遍历所有 World，并在全部 Ready 后才允许卸载 DLL。 |
| `REG-04` | 目录为每个 owner 保存首个注册错误且不被后续错误覆盖；`ActivateComponentOwner` 在安装任何 World 前检查注册错误，失败时返回结构化结果且不修改状态；`RemoveComponentOwner` 忙时返回 Pending；项目模块 `ShutdownModule` 传播非成功结果。 |
| `REG-04A` | Installer 只提供激活和移除操作；不得增加 `GetOwnerStatus`、`HasOwnerError` 等外部查询接口或独立 owner 状态机。失败名称只保存在 Runtime 内部用于诊断；未激活的失败 owner 由 `ComponentSchemaInstaller::RemoveOwner` 清除并返回 `ModuleUnloadResult::Ready`。 |
| `REG-05` | 清理顺序固定为：`destroyStorage` 统计并销毁实例、析构非平凡成员、销毁 storage → 移除运行时/serialization 描述 → 卸载 DLL；不得依赖已删除的 `removeAll`/`resetStorage` 双接口。 |
| `REG-06` | 目录安装/移除只在 EngineRuntime 帧边界、所有者线程执行；Framework 不得反向依赖 EngineRuntime/Project。 |
| `REG-07` | 不维护 `liveCount` 或其他组件实例计数镜像；EnTT storage 是实例数的唯一事实来源。普通增删和加载必须经过 `ComponentRegistry`，`decodeAndEmplace` 只能由 `ComponentRegistry::Load` 内部调用；销毁数量只作诊断，不作为卸载状态或一致性判断。 |
| `SER-01` | `SceneSerializer` 不得包含具体业务组件字段分支；只通过组件目录和 codec 按 `(ownerModuleId, localName)` 完整身份读写。 |
| `SER-02` | Framework 不依赖 JSON；Project 层实现结构化读写，Framework 只持有通用序列化接口。 |
| `SER-03` | 未知组件或字段解码失败必须在清空当前 World 前使整次加载失败。 |
| `SER-04` | 资源引用只保存 `AssetId` 或稳定 ID；实体引用使用场景索引或稳定引用并重映射。禁止原始 `EntityId`、`shared_ptr`、裸指针或 D3D12 句柄。 |
| `SER-05` | 场景写入 schema 3 结构化组件对象；禁止继续使用不透明项目组件字符串。 |
| `SER-06` | 场景中的每个组件条目必须同时保存 `ownerModuleId` 与 `localName`，并按该组合排序；不得只保存 `localName`，不得保存进程相关的 `ComponentTypeId`。 |
| `SER-07` | 当前组件注册、运行期描述和场景条目不得携带组件级 `schemaVersion` 占位字段；未来引入迁移时再由显式迁移定义自动确定版本，不要求普通组件手填版本。 |
| `OLD-01` | 迁移完成后删除手写 `save/load`、逐组件注册、RenderLab 编解码和 SceneSerializer 硬编码；禁止保留 fallback。 |
| `OLD-02` | 不实现 schema 2 兼容读取或迁移工具；功能稳定后尝试重新生成仓库场景，失败不阻塞交付。 |
| `TEST-01` | 必须恢复 Framework 组件测试，覆盖 PFR 字段名、普通方法、非平凡成员、模板具体实例、多 World、DLL 卸载/重载。 |
| `TEST-02` | 必须包含非聚合组件编译失败测试、不可序列化字段编译失败测试、自动注册不依赖集中清单测试和 SDK staging 测试。 |

### B2. 关键文件职责

| 文件 | 职责 |
|---|---|
| `Engine/Source/ThirdParty/boost/pfr/` | 固定 Boost.PFR 头文件和许可证，不包含 Boost.Serialization。 |
| `Engine/Source/Runtime/Framework/Public/Common/SerializationValue.h` | 与 JSON 无关的通用值/字段读写接口或值树。 |
| `Engine/Source/Runtime/Framework/Public/Common/ValueCodec.h` | concepts 分发、递归值类型 codec、ADL 检测和 `SerializableValue<T>` 约束。 |
| `Engine/Source/Runtime/Framework/Public/Common/ComponentReflection.h` | PFR 聚合检查、字段遍历、组件反射操作生成。 |
| `Engine/Source/Runtime/Framework/Public/Ecs/ComponentRegistration.h` | `DSM_REGISTER_COMPONENT`、公开组件描述和跨 DLL 注册入口；不暴露完整目录类。 |
| `Engine/Source/Runtime/Framework/Public/Ecs/ComponentSchemaAccess.h` | Project/Editor 使用的引擎侧组件 schema、保存、验证和加载桥接接口。 |
| `Engine/Source/Runtime/Framework/Private/Ecs/ComponentRegistry.*` | 每 World 的组件安装、普通增删、统一加载入口和 owner 清理；实例数直接读取 storage，不保存镜像计数。 |
| `Engine/Source/Runtime/EngineRuntime/Private/ComponentSchemaCatalog.*` | EngineRuntime 私有的模块元数据目录、owner 内 `localName` 唯一性、`(ownerModuleId, localName)` 索引和首个注册错误；不保存激活状态。 |
| `Engine/Source/Runtime/EngineRuntime/Private/ComponentSchemaInstaller.*` | 读取 EngineRuntime 私有目录，激活/移除 owner，并把运行时描述安装到 World。 |
| `Engine/Source/Runtime/EngineRuntime/Private/RuntimeWorlds.*` | 多 World 安装、后创建 World 补齐、Pending/Ready 清理。 |
| `Engine/Source/Runtime/Launch/RuntimeHostSupport.*` | 在项目模块 Load/Startup/Validate/Stop 边界激活、回滚和移除组件 owner。 |
| `Engine/Source/Runtime/Project/Private/Serializer/SceneSerializer.cpp` | 删除具体组件分支，通过 `ComponentSchemaAccess` 读写 schema 3。 |
| `Projects/RenderLab/Source/RenderLabDlssValidationScripts.cpp` | 使用逐组件注册；删除手写编解码和注册样板。 |
| `Projects/RenderLab/Source/RenderLabModule.cpp` | 不丢失 owner 清理 Pending/失败结果。 |
| `Engine/Tools/DSMTools/src/Commands.cpp` | `stage-sdk` 复制 PFR 头文件和许可证，更新 SDK manifest。 |
| `Engine/BuildSystem/DSMEngineTargets.cmake` | 新增 `EngineBoostPfr` 并传播到 `DSMEngineProjectSdk`；为模块 target 注入 canonical `DSM_MODULE_ID`。 |
| `Engine/Source/Runtime/Framework/CMakeLists.txt` | Framework 链接 `EngineBoostPfr` 并传播其公共 include。 |
| `Engine/BuildSystem/DSMProjects.cmake` | 为项目模块注入 canonical `DSM_MODULE_ID`，确保注册 owner 与卸载 owner 一致。 |

### B3. 实施里程碑

#### M1：PFR 和值 codec 基础

工作：

1. 引入 Boost.PFR 1.93.0 头文件和许可证，新增 `EngineBoostPfr` INTERFACE target。
2. 实现 `SerializationValue`、`ValueCodec<T>`、`HasAdlValueCodec`、空结构体 tag、`Priority<N>` selector、`ValueCodecSelector<T>`、`ValueCodecImpl<Tag,T>` 分类和聚合组件递归遍历。
3. 实现算术、枚举、字符串、`OptionalLike`、`MapLike`、`SequenceLike`、Math、AssetId、嵌套聚合和 ADL 适配。
4. 添加 `std::is_aggregate_v`、默认可构造和字段 codec 编译期约束。
5. 覆盖普通方法、非平凡成员、模板具体类型 `<T>`、ADL 自定义值格式、类型同时匹配多个类别时的优先级和不可序列化字段测试。
6. 覆盖字段类型为继承类型、私有字段类型、带自定义构造但有默认构造的类型，以及无默认构造字段被拒绝的测试。

完成判据：`InventoryData` 等聚合组件无需手写 `save/load` 即可保存/加载；非聚合和不可序列化字段编译失败并给出清晰诊断。

#### M2：逐组件自注册和模块目录

工作：

1. 实现 `DSM_REGISTER_COMPONENT`、`DSM::ComponentRegistration::Detail::AutoComponentRegistrar<T>` 和 owner 注入。
2. 实现 EngineRuntime 私有 `ComponentSchemaCatalog`、`ComponentSchemaInstaller`、owner 内 `localName` 唯一性，以及每个 owner 的首个注册错误记录。
3. 模块 `RegisterModule`/`ShutdownModule` 前后由 Host/EngineRuntime 完成 owner 激活和清理；激活失败时在模块初始化前返回具体注册错误。
4. 模块激活、Load、Startup 或 Validate 失败时回滚 owner 目录，不留下静态注册产生的悬空指针。
5. 验证模块内每个组件的注册对象不依赖集中清单，并且 Debug/Release 不被链接裁剪。
6. 增加两个组件在不同 cpp 中自动注册并同时可见的 DLL 测试。
7. 增加两个 owner 注册相同 `localName` 可以共存，以及同一 owner 重复 `localName` 时激活返回 `DuplicateLocalName`、未安装到任何 World 且可清理后卸载 DLL 的测试。

完成判据：新增组件只需实现类型和一行 `DSM_REGISTER_COMPONENT`；模块加载后所有 World 自动可见；同一 owner 重复 `localName`、重复类型和 owner 冲突均失败；不同 owner 的相同 `localName` 可以共存。

#### M3：Project 通用序列化

工作：

1. 通过 `ComponentSchemaAccess` 实现 Project 层结构化 writer/reader，不建立第二份组件 schema 目录。
2. 将 `SceneSerializer` 升级为 schema 3，删除具体组件字段分支。
3. 加载前按 `(ownerModuleId, localName)` 完成组件类型和字段校验；失败不清空现有 World。
4. 实现场景实体引用的对象索引/稳定引用重映射。
5. 删除旧 `projectComponents` 不透明字符串路径和 schema 2 兼容路径。
6. 增加回归检查，确认不存在模块级 `ComponentList` 和公开整组件 `ComponentCodec<T>` API。

完成判据：只通过组件目录即可完整保存/加载内建聚合组件和项目组件；修改或删除某个组件的保存代码不影响 SceneSerializer。

#### M4：EngineRuntime 多 World 与 DLL 生命周期

工作：

1. 实现 owner 激活、目录安装、目录移除和实时 World 状态检查；注册失败时不安装任何 World，World 安装中途失败时回滚并保持 owner 未激活。
2. 新建 World 自动继承所有已激活模块目录。
3. 任一 World 忙时 `RemoveComponentOwner` 返回 Pending；DLL 保持加载。
4. 通过 `destroyStorage` 清理全部组件实例、非平凡成员和 storage；返回的销毁数量只用于诊断，
   清理完成后依据各 World 的实时状态允许卸载 DLL。
5. 更新 Host 模块会话，确保 Stop/Pending、失败回滚和 DLL 保留顺序正确。
6. 增加多 World、重载、重复安装和外部项目模块测试。

完成判据：包含 `std::string/vector/map` 的项目组件在 DLL 卸载前全部析构；模块重载后组件目录重新可用。

#### M5：迁移内建组件与 RenderLab

工作：

1. 为 `EntityInfo`、`LocalTransformData`、Camera、Light、MeshRenderer 提供 PFR 组件注册。
2. `Hierarchy`、`WorldTransformData` 保持结构/派生状态，不进入通用持久化目录。
3. 将 `DlssValidationMotionData` 改回普通聚合结构，删除 RenderLab 手写 codec 和组件注册函数。
4. 将 DLSS 验收逻辑迁到项目验证工具/测试。
5. 功能稳定后尝试重新生成 `Projects/RenderLab/Content/Scenes/**` 为 schema 3；失败记录原因，不作为阻塞项。

完成判据：RenderLab 自定义组件自动注册；DLSS 场景保存/清空/重载后对象、内建组件、Behaviour 和项目组件恢复，移动行为连续两帧仍有效。

#### M6：删除旧实现和完整验证

工作：

1. 删除 `ComponentRegistrationOptions` 回调、手写项目注册 API、旧序列化入口和旧的 `ComponentTraits` 重复策略。
2. 恢复 `Engine/Source/Runtime/Framework/Tests`，加入 PFR 和 DLL 测试。
3. 更新 SDK staging，确认外部项目获得 PFR 头和许可证。
4. 完成 Debug/Release、Engine/RenderLab、Host、validate、smoke、卸载重载和跨模块测试。

完成判据：全验证矩阵通过；仓库中不存在逐组件 `save/load`、`RegisterValidationComponent` 或 `SceneSerializer` 类型特判。

## 验证 (Validation)

PFR 基础能力已在独立验证仓库中通过 MSVC 19.52、Visual Studio 18 2026、`stdcpp23`：

- `get_name`、`names_as_array` 字段名和顺序正确；
- `InventoryData` 带普通方法仍可反射 4 个字段；
- `string/vector/unordered_map/optional` 和嵌套结构体保存/加载通过；
- `ValueBox<int>` 模板具体实例反射通过；
- 项目 DLL 中创建、析构、`FreeLibrary` 和重新加载通过；
- 非聚合自定义构造函数类型在编译期被拒绝。

DSMEngine 实现后执行：

```powershell
cmake --preset engine
cmake --build --preset engine-debug
cmake --preset renderlab
cmake --build --preset renderlab-debug
cmake --build --preset renderlab-release
cmake --build --preset engine-debug --target DSMFrameworkTests
python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --validate-runtime
.\Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json
```

必须覆盖：

- 聚合组件、普通成员函数、非平凡字段、嵌套聚合和模板具体实例。
- `ValueCodec` 通过 concepts 自动处理标准容器，并验证 ADL 特殊值格式；不得出现逐 STL 容器特化。
- 字段类型为非聚合/继承/私有实现但有 `ValueCodec`/ADL 时可以通过；无默认构造的按值字段必须编译失败。
- 验证 `std::array` 等同时满足多个条件的类型按固定优先级选择 sequence 而非 aggregate；ADL 优先于聚合，显式 `ValueCodec<T>` 特化优先于 selector。
- 非聚合、私有字段、继承、用户构造函数、虚函数和不可序列化字段编译失败。
- 每组件独立 `.cpp` 自注册，不依赖模块集中清单。
- 两个 owner 注册相同 `localName` 可以同时存在并按完整身份分别查找；同一 owner 重复
  `localName` 在目录记录 `DuplicateLocalName`，激活返回 `RegistrationFailed` 和该错误码；
  任一 World 都未安装该 owner，清理目录后可卸载项目 DLL。
- 场景组件条目必须保存并校验 `(ownerModuleId, localName)`，不得保存或依赖 `ComponentTypeId`。
- 多 World、新 World、Pending→Ready、DLL 卸载/重载和 owner 冲突。
- `ComponentRegistry::Load` 是唯一加载入口，SceneSerializer 不持有或调用
  `decodeAndEmplace`；清理含非平凡成员的项目组件时，`destroyStorage` 返回真实实例数，
  不依赖额外计数缓存。
- SceneSerializer 不包含具体组件字段名，错误文档不清空现有 World。
- SDK staging 包含 PFR 头文件和许可证，项目只通过 `DSMEngineProjectSdk`/`DSMEngineRuntime` 访问。

人工检查：

- 源码中不存在 `DSM_COMPONENT`、字段列表宏、`DSMHeaderTool` 或 `.gen.h`。
- 组件源码中每个组件只有普通结构和自己的 `DSM_REGISTER_COMPONENT`。
- `SceneSerializer.cpp` 不包含 Camera/Light/MeshRenderer 字段名。
- 未引入 Boost.Serialization、Clang 或 libclang。

## 进展 (Progress)

- [x] 完成 Boost.PFR 1.93.0 独立验证。
- [x] 完成用户决策：允许破坏式升级、不保留 schema 2 兼容路径。
- [x] 完成最终方案：逐组件自注册、无整组件 codec 逃生口。
- [x] 完成 ExecPlan 草案。
- [x] M1：PFR 与 ValueCodec 基础。
- [x] M2：逐组件自注册与模块目录。
- [x] M3：Project 结构化序列化。
- [x] M4：EngineRuntime 多 World 与 DLL 生命周期。
- [x] M5：迁移内建组件与 RenderLab。
- [x] M6：删除旧实现与完整验证。

## 意外与发现 (Surprises & Discoveries)

- Boost.PFR 1.93.0 在当前 MSVC 19.52/C++23 下能取得聚合字段名和顺序。
- 带普通非虚成员函数且无用户自定义构造函数的类型仍满足聚合条件。
- `std::string`、`std::vector`、`std::unordered_map`、`std::optional` 和嵌套 `Item` 不影响字段反射。
- 继承、私有/受保护字段和用户自定义构造函数不能作为默认组件反射模型。
- PFR 不自动发现模板实例和 DLL 中类型；组件实现文件需要自己的 `DSM_REGISTER_COMPONENT`。
- 项目 DLL 的静态注册对象必须在 Debug/Release 中验证保留，必要时增加链接锚点。
- `Hierarchy`、`WorldTransformData` 需要运行时操作但不能进入持久化目录，描述中增加 runtime-only
  `persistent` 标记，由内建注册文件显式登记。
- `destroyStorage` 即使 storage 中实例数为 0 也必须执行 `registry.reset`。否则项目 DLL 卸载后，
  World 关闭时 EnTT 仍会调用这块 storage 的析构注册，触发已卸载模块代码。
- `AssetId` 的数值只在当前资源映射中有效。字段 codec 保存资源种类、source/local 稳定键，
  读档时通过 `AssetRegistry::ResolveOrLoad` 重新注册模型及其 mesh/material，不能只写数字；
  这避免了在 SceneSerializer 中恢复 MeshRenderer 类型分支。
- 仓库四份 RenderLab 场景均为模型引用格式，已转换为 schema 3；没有内联网格或 Camera 导致的信息损失。

## 决策记录 (Decision Log)

- 采用 Boost.PFR 1.93.0，不使用自研 Header Tool、受限解析器或 Clang AST。
- 不引入 Boost.Serialization；序列化格式和 schema 版本由 DSM 控制。
- 组件不需要 `DSM_COMPONENT()` 等标记；字段反射由 PFR 完成，注册由组件自己的 `DSM_REGISTER_COMPONENT` 完成。
- 每个组件处理自己的 `localName` 和注册，不维护模块级 `ComponentList` 集中清单。
- 公开入口只有 `DSM_REGISTER_COMPONENT`；宏支撑代码位于 `DSM::ComponentRegistration::Detail`，完整目录类不进入项目可见头文件。
- 组件保持公开数据、默认构造、普通非虚方法和组合代替继承。
- `ValueCodec<T>` 用 concepts 自动处理标准容器和公共值类型，不再逐个列出 STL 特化；特殊值格式使用 ADL 函数扩展。
- `ValueCodec<T>` 的内部分发采用 selector/tag dispatch，不使用持续增长的长 `if constexpr` 链。
- 类别 tag 使用空结构体；`Priority<N>` 只用于编译期解决多重 concept 匹配，优先级固定为显式特化 > ADL > 专用标量/字符串/optional/map/sequence > PFR 聚合，不进行运行时编码重试。
- 不提供公开整组件 `ComponentCodec<T>`；只有字段类型通过 `ValueCodec<T>` 扩展。
- 不另设临时描述和拥有型记录两套结构；统一使用拥有 `std::string` 的
  `ComponentSchemaDescriptor`，注册时移动进目录，安装到 World 时复制，操作回调保持内部可见。
- 非聚合、私有字段、用户自定义构造函数等类型在编译期拒绝。
- owner 来自 CMake 注入的稳定模块 ID，组件注册对象只操作元数据目录，不访问 World。
- 静态注册错误由目录按 owner 保存首个错误，Installer 激活时返回结构化失败；Host 清理未安装
  记录后卸载 DLL，不增加外部状态查询接口或独立 owner 状态机。
- 组件完整身份采用 `(ownerModuleId, localName)`：模块负责建立命名空间，`localName` 只在
  owner 内唯一，不同模块可以使用相同 `localName`；场景保存完整二元组，不保存进程内
  `ComponentTypeId`。
- 组件实例和 storage 仍按 World 隔离；新 World 自动接收已激活模块目录。
- 删除组件级 `schemaVersion` 参数和存储字段；当前依靠默认值、未知字段忽略和字段解码失败处理
  结构变化。未来出现真实迁移需求时，再由迁移定义自动确定版本。
- 运行时描述不保存未使用的 `size/alignment` 和运行时 `policy`；`destroyStorage` 合并实例清理与 storage 销毁，并返回销毁数量用于诊断。
- 结构组件使用 runtime-only schema：仍提供普通增删查和统一清理操作，但场景持久化目录按
  `persistent` 标记跳过，不靠组件名称分支排除。
- `AssetId` 使用 ADL 值 codec 保存 `{kind, source, local}`；读档时资源模块按稳定键懒加载。
  原始数值只作为无法取得稳定键时的诊断回退，不承担跨进程资产解析。
- 组件实例数量直接读取 EnTT storage，不维护 `liveCount` 或 owner 统计镜像；加载统一经过
  `ComponentRegistry::Load`，销毁数量只用于诊断。目录不保存激活状态，Installer 只记录已激活
  owner ID，World 清理以实时状态为准。
- 场景格式升级为 schema 3，接受破坏式升级；不实现 schema 2 兼容读取或迁移工具。
- 持久化实体引用使用场景对象索引或稳定引用并加载时重映射，禁止原始 `EntityId`。
- 项目 DLL 卸载前清理全部实例、storage、owner 元数据和 codec；Pending/失败不得卸载 DLL。

## 结果与复盘 (Outcomes & Retrospective)

### 实际结果

- 引入固定 Boost.PFR 1.93.0 头文件和许可证，新增 `EngineBoostPfr`，SDK staging 包含 44 个头文件
  和许可证。
- 实现 `SerializationValue`、tag dispatch `ValueCodec<T>`、PFR 组件操作生成、
  `DSM_REGISTER_COMPONENT` 和拥有字符串的 `ComponentSchemaDescriptor`。
- EngineRuntime 实现私有 `ComponentSchemaCatalog` 与 `ComponentSchemaInstaller`，支持
  `(ownerModuleId, localName)` 身份、首个注册错误、Host 激活/回滚/卸载和多 World 安装路径。
- ComponentRegistry 删除 `liveCount` 和旧 `std::function` save/load，统一经过
  `ComponentRegistry::Load`，`destroyStorage` 直接清理 EnTT storage。
- SceneSerializer 改为 schema 3 全组件目录读写，不包含 Camera、Light、MeshRenderer 或项目组件
  字段名分支；错误文档在清空 World 前失败。
- RenderLab 组件改为单行宏自注册，删除手写编解码、旧注册函数和 ComponentTraits 稳定名。
- 四份 RenderLab 仓库场景已转换为 schema 3。

### 验证证据

- `.tmp/verification/generated-reflection-tests-build.log`
- `.tmp/verification/generated-reflection-ctest.log`
- `.tmp/verification/generated-reflection-dsmtool-selftest.log`
- `.tmp/verification/generated-reflection-stage-sdk.log`
- `.tmp/verification/generated-reflection-renderlab-validation.log`
- `.tmp/verification/generated-reflection-release-validation.log`
- `.tmp/verification/generated-reflection-smoke-frames.log`
- `.tmp/verification/generated-reflection-editor-validate.log`

### 剩余风险

- 当前正向测试覆盖聚合、ADL、模板实例、注册冲突和实际 DLL 卸载；负向类型目前通过
  `static_assert` 和模板约束保证，尚未建立独立 compile-fail 构建矩阵。
- EngineRuntime 已具备遍历全部受管 World 的安装/移除路径，但现有运行时通常只创建活动 World；
  同时多 World 的长期压力场景仍适合后续专项测试。
