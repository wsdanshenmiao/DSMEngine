#pragma once

#include "Component/CameraComponent.h"
#include "Component/Light.h"
#include "Component/MeshRenderer.h"
#include "Component/NativeScriptComponent.h"
#include "Component/TransformComponent.h"
#include "DSM/Engine/ModuleExport.h"
#include "ObjectHandle.h"

#include <functional>
#include <string_view>

namespace DSM
{
    class DSM_SCENE_API GameObject
    {
    public:
        GameObject() = default;
        GameObject(SceneHandle scene, ObjectHandle object) noexcept
            : m_Scene(scene), m_Object(object) {}

        bool operator==(const GameObject&) const noexcept = default;
        bool IsValid() const noexcept;
        SceneHandle GetSceneHandle() const noexcept { return m_Scene; }
        ObjectHandle GetHandle() const noexcept { return m_Object; }

        std::string_view GetName() const noexcept;
        std::string_view GetTag() const noexcept;
        bool IsEnabled() const noexcept;
        void SetName(std::string_view name) const;
        void SetTag(std::string_view tag) const;
        void SetEnabled(bool enabled) const noexcept;
        GameObject GetParent() const noexcept;
        uint32_t GetChildCount() const noexcept;
        GameObject GetChild(uint32_t index) const noexcept;
        void SetParent(GameObject parent) const noexcept;

        template <SceneComponent T>
        bool HasComponent() const noexcept
        {
            return SceneComponentAccess::GetSceneComponentInstance(
                m_Scene, m_Object, T::TypeId) != 0;
        }

        template <SceneComponent T>
        T GetComponent() const noexcept
        {
            const uint64_t instance = SceneComponentAccess::GetSceneComponentInstance(
                m_Scene, m_Object, T::TypeId);
            return instance != 0
                ? T(ComponentHandle{m_Scene, m_Object, instance})
                : T{};
        }

        template <SceneComponent T>
        T AddComponent() const
        {
            const uint64_t instance = SceneComponentAccess::AddSceneComponentInstance(
                m_Scene, m_Object, T::TypeId);
            return instance != 0
                ? T(ComponentHandle{m_Scene, m_Object, instance})
                : T{};
        }

        template <SceneComponent T>
        bool RemoveComponent() const noexcept
        {
            return SceneComponentAccess::RemoveSceneComponentInstance(
                m_Scene, m_Object, T::TypeId);
        }

    private:
        SceneHandle m_Scene{};
        ObjectHandle m_Object{};
    };
}

namespace std
{
    template <>
    struct hash<DSM::GameObject>
    {
        size_t operator()(const DSM::GameObject& object) const noexcept
        {
            size_t seed = std::hash<uint64_t>{}(object.GetSceneHandle().value);
            const size_t objectHash = std::hash<uint64_t>{}(object.GetHandle().value);
            return seed ^ (objectHash + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2));
        }
    };
}
