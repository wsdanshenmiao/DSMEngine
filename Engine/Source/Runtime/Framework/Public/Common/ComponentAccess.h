#pragma once

#include <concepts>
#include <type_traits>
#include "FrameworkTypes.h"

namespace DSM
{
    struct EntityInfo;
    struct Hierarchy;
    struct LocalTransformData;
    struct WorldTransformData;
    struct CameraData;
    struct LightData;
    struct MeshRendererData;

    template <typename T>
    struct ComponentKindTraits;

    template <> struct ComponentKindTraits<EntityInfo> { static constexpr ComponentKind value = ComponentKind::EntityInfo; };
    template <> struct ComponentKindTraits<Hierarchy> { static constexpr ComponentKind value = ComponentKind::Hierarchy; };
    template <> struct ComponentKindTraits<LocalTransformData> { static constexpr ComponentKind value = ComponentKind::LocalTransform; };
    template <> struct ComponentKindTraits<WorldTransformData> { static constexpr ComponentKind value = ComponentKind::WorldTransform; };
    template <> struct ComponentKindTraits<CameraData> { static constexpr ComponentKind value = ComponentKind::Camera; };
    template <> struct ComponentKindTraits<LightData> { static constexpr ComponentKind value = ComponentKind::Light; };
    template <> struct ComponentKindTraits<MeshRendererData> { static constexpr ComponentKind value = ComponentKind::MeshRenderer; };

    template <typename T>
    constexpr ComponentKind ComponentKindOf() noexcept
    {
        return ComponentKindTraits<std::remove_cvref_t<T>>::value;
    }

    template <typename T>
    concept FrameworkComponent = requires
    {
        ComponentKindOf<std::remove_cvref_t<T>>();
    };

    struct GameObjectComponentPolicy
    {
        // 普通玩法组件默认三项开放；基础组件只需在组件定义旁覆盖自己的策略。
        bool readable{true};
        bool writable{true};
        bool allowAddRemove{true};
    };

    template <typename T>
    inline constexpr GameObjectComponentPolicy GameObjectComponentPolicyV{};

    template <> inline constexpr GameObjectComponentPolicy GameObjectComponentPolicyV<EntityInfo>{true, false, false};
    template <> inline constexpr GameObjectComponentPolicy GameObjectComponentPolicyV<Hierarchy>{true, false, false};
    template <> inline constexpr GameObjectComponentPolicy GameObjectComponentPolicyV<LocalTransformData>{true, true, false};
    template <> inline constexpr GameObjectComponentPolicy GameObjectComponentPolicyV<WorldTransformData>{true, false, false};

    template <typename T>
    concept GameObjectReadableComponent =
        FrameworkComponent<T> &&
        GameObjectComponentPolicyV<std::remove_cvref_t<T>>.readable;

    template <typename T>
    concept GameObjectMutableComponent =
        GameObjectReadableComponent<T> &&
        GameObjectComponentPolicyV<std::remove_cvref_t<T>>.writable;

    template <typename T>
    concept GameObjectAddRemoveComponent =
        GameObjectReadableComponent<T> &&
        GameObjectComponentPolicyV<std::remove_cvref_t<T>>.allowAddRemove;
}
