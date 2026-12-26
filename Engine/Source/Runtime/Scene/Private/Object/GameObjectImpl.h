#pragma once
#ifndef __GAMEOBJECT_H__
#define __GAMEOBJECT_H__

#include <memory>
#include <unordered_set>
#include "SceneImpl.h"


namespace DSM {
    class GameObjectImpl : public std::enable_shared_from_this<GameObjectImpl>
    {
    public:
        GameObjectImpl(ObjectID handle, uint64_t publicHandle, SceneImpl* scene);
        virtual ~GameObjectImpl() = default;

        virtual void Update(float deltaTime) {}

        ObjectID GetID() const noexcept { return m_Handle; }
        uint64_t GetPublicHandle() const noexcept { return m_PublicHandle; }
        SceneHandle GetSceneHandle() const noexcept { return m_World->GetHandle(); }
        uint64_t AllocateComponentInstanceId() noexcept { return m_NextComponentInstanceId++; }

        const std::string& GetName() const noexcept { return m_Name; }
        void SetName(const std::string& name) noexcept { m_Name = name; MarkSceneDirty(); }

        const std::string& GetTag() const noexcept { return m_Tag; }
        void SetTag(const std::string& tag) noexcept { m_Tag = tag; MarkSceneDirty(); }

        bool IsEnabled() const noexcept { return m_Enabled; }
        void SetEnabled(bool enabled) noexcept { m_Enabled = enabled; MarkSceneDirty(); }
        void MarkSceneDirty() noexcept { m_World->SetDirty(true); }

        template <typename... Args>
        bool HasComponent() const noexcept { return m_World->m_Registry.all_of<Args...>(m_Handle); }

        template <typename... Args>
        auto GetComponent() noexcept { return m_World->m_Registry.try_get<Args...>(m_Handle); }
        template <typename... Args>
        const auto GetComponent() const noexcept { return m_World->m_Registry.try_get<Args...>(m_Handle); }

        template <typename T, typename... Args>
        T* AddComponent(Args&&... args)
        {
            if(HasComponent<T>())
                return nullptr;

            T* component = &m_World->m_Registry.emplace<T>(
                m_Handle, shared_from_this(), std::forward<Args>(args)...);
            MarkSceneDirty();
            return component;
        }
        template <typename T, typename... Args>
        T* AddOrReplaceComponent(Args&&... args)
        {
            T* component = &m_World->m_Registry.emplace_or_replace<T>(
                m_Handle, shared_from_this(), std::forward<Args>(args)...);
            MarkSceneDirty();
            return component;
        }
        template <typename T>
        bool RemoveComponent() noexcept
        {
            if(!HasComponent<T>())
                return false;
            m_World->m_Registry.remove<T>(m_Handle);
            MarkSceneDirty();
            return true;
        }

        void AddChild(std::shared_ptr<GameObjectImpl> child);
        void AddChild(ObjectID childID);
        void RemoveChild(std::shared_ptr<GameObjectImpl> child);
        void RemoveChild(ObjectID childID);
        void SetParent(std::shared_ptr<GameObjectImpl> parent);
        void SetParent(ObjectID parentID);
        const auto& GetChildren() const noexcept { return m_Children; }
        std::shared_ptr<GameObjectImpl> GetParent() const noexcept { return m_Parent.lock(); }

        bool operator==(const GameObjectImpl& other) const noexcept { return m_Handle == other.m_Handle && m_World == other.m_World; }

        operator ObjectID() const noexcept { return m_Handle; }

    protected:
        std::unordered_set<std::shared_ptr<GameObjectImpl>> m_Children{};
        std::weak_ptr<GameObjectImpl> m_Parent{};

        std::string m_Name{"GameObject"};
        std::string m_Tag{"Untagged"};

        SceneImpl* m_World;

        ObjectID m_Handle;
        uint64_t m_PublicHandle;
        uint64_t m_NextComponentInstanceId{1};

        bool m_Enabled = true;
    };
} // namespace DSM



#endif
