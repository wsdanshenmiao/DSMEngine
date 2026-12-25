#pragma once

#include "ComponentHandle.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace DSM::ComponentTypeIds
{
    inline constexpr uint64_t EngineNamespace = 0x44534D0000000000ull;

    constexpr ComponentTypeId MakeEngineId(uint32_t localId) noexcept
    {
        return ComponentTypeId{EngineNamespace | localId};
    }

    inline constexpr ComponentTypeId Transform = MakeEngineId(0x00010001u);
    inline constexpr ComponentTypeId Camera = MakeEngineId(0x00010002u);
    inline constexpr ComponentTypeId MeshRenderer = MakeEngineId(0x00010003u);
    inline constexpr ComponentTypeId Light = MakeEngineId(0x00010004u);
    inline constexpr ComponentTypeId NativeScript = MakeEngineId(0x00010005u);

    inline constexpr std::string_view TransformKey = "dsm.scene.transform";
    inline constexpr std::string_view CameraKey = "dsm.scene.camera";
    inline constexpr std::string_view MeshRendererKey = "dsm.scene.mesh-renderer";
    inline constexpr std::string_view LightKey = "dsm.scene.light";
    inline constexpr std::string_view NativeScriptKey = "dsm.scene.native-script";

    inline constexpr std::array<ComponentTypeId, 5> BuiltIn{
        Transform,
        Camera,
        MeshRenderer,
        Light,
        NativeScript
    };

    constexpr bool AreBuiltInIdsUnique() noexcept
    {
        for (size_t left = 0; left < BuiltIn.size(); ++left) {
            for (size_t right = left + 1; right < BuiltIn.size(); ++right) {
                if (BuiltIn[left] == BuiltIn[right]) {
                    return false;
                }
            }
        }
        return true;
    }

    static_assert(AreBuiltInIdsUnique(), "内建场景组件 TypeId 不得重复");
}
