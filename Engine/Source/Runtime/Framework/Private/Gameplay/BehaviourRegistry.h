#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <typeindex>
#include <unordered_map>
#include "Behaviour.h"

namespace DSM
{
    struct BehaviourTypeDescriptor
    {
        BehaviourTypeId id{};
        std::string ownerModuleId{};
        int updateOrder{};
        bool allowMultiplePerEntity{};
        uint64_t registrationSequence{};
        bool acceptingInstances{true};
        std::function<std::unique_ptr<Behaviour>()> factory{};
        std::type_index runtimeType{typeid(void)};
    };

    class BehaviourRegistry
    {
    public:
        bool Register(BehaviourTypeDescriptor descriptor);
        bool Unregister(BehaviourTypeId type);
        std::unique_ptr<Behaviour> Create(BehaviourTypeId type) const;
        const BehaviourTypeDescriptor* Find(BehaviourTypeId type) const noexcept;
        const BehaviourTypeDescriptor* Find(std::type_index runtimeType) const noexcept;
        const BehaviourTypeDescriptor* FindByName(std::string_view name) const noexcept;
        bool HasRuntimeType(std::type_index type) const noexcept;
        void UnregisterOwner(std::string_view ownerModuleId);
        void Clear() noexcept;

    private:
        std::unordered_map<uint64_t, BehaviourTypeDescriptor> m_Types{};
    };

    uint64_t HashBehaviourTypeName(std::string_view name) noexcept;
}
