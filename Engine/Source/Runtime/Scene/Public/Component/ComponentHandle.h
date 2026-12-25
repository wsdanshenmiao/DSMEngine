#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "ObjectHandle.h"

#include <concepts>
#include <cstdint>

namespace DSM
{
    struct ComponentTypeId
    {
        uint64_t value = 0;

        constexpr bool IsValid() const noexcept { return value != 0; }
        constexpr bool operator==(const ComponentTypeId&) const noexcept = default;
    };

    template <typename T>
    concept SceneComponent = requires
    {
        { T::TypeId } -> std::convertible_to<ComponentTypeId>;
    } && std::default_initializable<T>;

    struct ComponentHandle
    {
        SceneHandle scene{};
        ObjectHandle object{};
        uint64_t instance = 0;

        constexpr bool IsValid() const noexcept
        {
            return scene.IsValid() && object.IsValid() && instance != 0;
        }

        constexpr bool operator==(const ComponentHandle&) const noexcept = default;
    };

    namespace SceneComponentAccess
    {
        DSM_SCENE_API uint64_t GetSceneComponentInstance(
            SceneHandle scene,
            ObjectHandle object,
            ComponentTypeId type) noexcept;
        DSM_SCENE_API uint64_t AddSceneComponentInstance(
            SceneHandle scene,
            ObjectHandle object,
            ComponentTypeId type);
        DSM_SCENE_API bool RemoveSceneComponentInstance(
            SceneHandle scene,
            ObjectHandle object,
            ComponentTypeId type) noexcept;
    }
}
