#pragma once

#include <cstdint>

namespace DSM
{
    class SerializationValue;

    // 稳定身份只保存编号，不拥有 World；有效编号之外的实例对象不可访问。
    struct WorldHandle
    {
        uint64_t value{};
        constexpr bool IsValid() const noexcept { return value != 0; }
        constexpr bool operator==(const WorldHandle&) const noexcept = default;
    };

    struct EntityId
    {
        uint64_t value{}; // 编码 EnTT entity 的索引与代际，0 表示空句柄
        constexpr bool IsValid() const noexcept { return value != 0; }
        constexpr bool operator==(const EntityId&) const noexcept = default;
    };

    struct EntityIdHash
    {
        size_t operator()(EntityId entity) const noexcept
        {
            return static_cast<size_t>(entity.value);
        }
    };

    struct AssetId
    {
        uint64_t value{};
        constexpr bool IsValid() const noexcept { return value != 0; }
        constexpr bool operator==(const AssetId&) const noexcept = default;
    };

    SerializationValue dsm_serialize_value(const AssetId& value);
    bool dsm_deserialize_value(
        const SerializationValue& input,
        AssetId& output);

    enum class UpdatePhase : uint8_t
    {
        FixedUpdate,
        Update,
        LateUpdate
    };

    struct ComponentTypeId
    {
        uint64_t value{};
        constexpr bool IsValid() const noexcept { return value != 0; }
        constexpr bool operator==(const ComponentTypeId&) const noexcept = default;
    };
}
