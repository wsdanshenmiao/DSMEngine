#pragma once

#include "ValueCodec.h"

#include <entt/entt.hpp>

#include <boost/pfr/core_name.hpp>
#include <boost/pfr/tuple_size.hpp>

#include <concepts>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace DSM::ComponentRegistration::Detail
{
    template <typename T>
    concept ReflectedComponent =
        std::is_aggregate_v<std::remove_cvref_t<T>> &&
        std::default_initializable<std::remove_cvref_t<T>> &&
        !std::is_polymorphic_v<std::remove_cvref_t<T>> &&
        requires
        {
            boost::pfr::tuple_size_v<std::remove_cvref_t<T>>;
        };

    template <typename T>
    bool EncodeComponent(
        const void* component,
        SerializationValue& output)
    {
        using Value = std::remove_cvref_t<T>;
        return component != nullptr &&
            ValueCodec<Value>::Encode(
                *static_cast<const Value*>(component),
                output);
    }

    template <typename T>
    bool ValidateComponent(const SerializationValue& input)
    {
        using Value = std::remove_cvref_t<T>;
        Value value{};
        return ValueCodec<Value>::Decode(input, value);
    }

    template <typename T>
    bool DecodeAndEmplaceComponent(
        void* rawRegistry,
        std::uint32_t rawEntity,
        const SerializationValue& input,
        bool replace)
    {
        using Value = std::remove_cvref_t<T>;
        auto& registry = *static_cast<entt::registry*>(rawRegistry);
        const auto entity = static_cast<entt::entity>(rawEntity);
        if(!registry.valid(entity))
        {
            return false;
        }
        if(!replace && registry.all_of<Value>(entity))
        {
            return false;
        }
        Value value{};
        if(!ValueCodec<Value>::Decode(input, value))
        {
            return false;
        }
        if(replace)
        {
            (void)registry.emplace_or_replace<Value>(entity, std::move(value));
        }
        else
        {
            (void)registry.emplace<Value>(entity, std::move(value));
        }
        return true;
    }
}
