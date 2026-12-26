#pragma once
#ifndef __SCENE_H__
#define __SCENE_H__

#include <unordered_map>
#include <unordered_set>
#include <entt/entt.hpp>
#include "ObjectHandle.h"
#include "Utils/Utils.h"



namespace DSM {
    class GameObjectImpl;

    using ObjectID = entt::entity;
	constexpr ObjectID c_InvalidObjectID = entt::null;

    class SceneImpl
    {
        friend class GameObjectImpl;
    public:
        using ObjectCallback = std::function<void(std::shared_ptr<GameObjectImpl>)>;

        SceneImpl() = default;
        ~SceneImpl();

        SceneImpl(const SceneImpl& other);
        SceneImpl& operator=(const SceneImpl& other);

        SceneImpl(SceneImpl&& other);
        SceneImpl& operator=(SceneImpl&& other);

        void Update(float deltaTime);
        void OnGUI();

        bool IsDirty() const noexcept { return m_IsDirty; }
        void SetDirty(bool dirty) { m_IsDirty = dirty; }
        SceneHandle GetHandle() const noexcept { return m_Handle; }
        void SetHandle(SceneHandle handle) noexcept { m_Handle = handle; }
        void CopyFrom(const SceneImpl& source) { CopyScene(*this, source); }

        const std::string& GetSceneFilePath() const noexcept { return m_SceneFilePath; }
        void SetSceneFilePath(const std::string& path) { m_SceneFilePath = path; }

        const std::weak_ptr<GameObjectImpl> GetObjectByID(ObjectID objectID) const;
        std::weak_ptr<GameObjectImpl> GetObjectByID(ObjectID objectID);
        std::weak_ptr<GameObjectImpl> GetObjectByHandle(uint64_t objectHandle) const;

        ObjectID CreateObject(const std::string& name = {});
        void DestroyObject(ObjectID objectID);

        template <typename... Component>
        auto GetObjectsWithComponents() const { return m_Registry.view<Component...>(); }
        template <typename... Component>
        auto GetObjectsWithComponents() { return m_Registry.view<Component...>(); }

        template <typename Func> requires std::invocable<Func, entt::entity> &&
            std::same_as<std::invoke_result_t<Func, entt::entity>, void>
        void TraverseAllEntity(Func func) const
        {
            m_Registry.view<entt::entity>().each(func);
        }

        auto& GetAllObjects() { return m_Objects; }
        const auto& GetAllObjects() const { return m_Objects; }
        const auto& GetRootObjects() const { return m_RootObjects; }

    private:
        static void CopyScene(SceneImpl& dest, const SceneImpl& src);

    private:
        entt::registry m_Registry{};

        std::unordered_map<ObjectID, std::shared_ptr<GameObjectImpl>> m_Objects{};
        std::unordered_map<uint64_t, std::weak_ptr<GameObjectImpl>> m_ObjectHandles{};
        std::unordered_set<std::shared_ptr<GameObjectImpl>> m_RootObjects{};

        SceneHandle m_Handle{};
        std::string m_SceneFilePath{};

        bool m_IsDirty{ false };
    };
} // namespace DSM



#endif
