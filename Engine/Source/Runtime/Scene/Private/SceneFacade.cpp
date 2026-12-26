#include "Scene.h"
#include "SceneFacadeInternal.h"
#include "SceneImpl.h"
#include "Object/GameObjectImpl.h"
#include "Component/Component.h"
#include "Component/ComponentRegistry.h"

#include <atomic>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace DSM
{
    namespace
    {
        struct SceneEntry
        {
            std::shared_ptr<SceneImpl> scene{};
            uint32_t handleReferences = 0;
        };

        std::mutex g_SceneRegistryMutex{};
        std::unordered_map<SceneImpl*, uint64_t> g_SceneHandles{};
        std::unordered_map<uint64_t, SceneEntry> g_ScenesByHandle{};
        Scene g_ActiveScene{};
        SceneHandle RegisterScene(const std::shared_ptr<SceneImpl>& scene) noexcept
        {
            if (scene == nullptr) {
                return {};
            }
            std::lock_guard lock(g_SceneRegistryMutex);
            if (const auto found = g_SceneHandles.find(scene.get());
                found != g_SceneHandles.end()) {
                return SceneHandle{found->second};
            }

            static std::atomic<uint64_t> nextSceneHandle{1};
            const uint64_t handle = nextSceneHandle.fetch_add(
                1, std::memory_order_relaxed);
            g_SceneHandles[scene.get()] = handle;
            g_ScenesByHandle.emplace(handle, SceneEntry{scene, 0});
            scene->SetHandle(SceneHandle{handle});
            return SceneHandle{handle};
        }

        std::shared_ptr<SceneImpl> ResolveScene(SceneHandle handle) noexcept
        {
            if (!handle.IsValid()) {
                return {};
            }
            std::lock_guard lock(g_SceneRegistryMutex);
            const auto found = g_ScenesByHandle.find(handle.value);
            if (found == g_ScenesByHandle.end()) {
                return {};
            }
            return found->second.scene;
        }

        std::shared_ptr<GameObjectImpl> ResolveObject(
            SceneHandle sceneHandle,
            ObjectHandle objectHandle) noexcept
        {
            auto scene = ResolveScene(sceneHandle);
            if (scene == nullptr || !objectHandle.IsValid()) {
                return {};
            }
            return scene->GetObjectByHandle(objectHandle.value).lock();
        }

    }

    std::shared_ptr<SceneImpl> ResolveSceneHandle(SceneHandle handle) noexcept
    {
        return ResolveScene(handle);
    }

    namespace SceneHandleRuntime
    {
        void Acquire(SceneHandle handle) noexcept
        {
            if (!handle.IsValid()) {
                return;
            }
            std::lock_guard lock(g_SceneRegistryMutex);
            const auto found = g_ScenesByHandle.find(handle.value);
            if (found != g_ScenesByHandle.end()) {
                ++found->second.handleReferences;
            }
        }

        void Release(SceneHandle handle) noexcept
        {
            if (!handle.IsValid()) {
                return;
            }
            std::shared_ptr<SceneImpl> releasedScene{};
            {
                std::lock_guard lock(g_SceneRegistryMutex);
                const auto found = g_ScenesByHandle.find(handle.value);
                if (found == g_ScenesByHandle.end()) {
                    return;
                }
                if (--found->second.handleReferences > 0) {
                    return;
                }
                releasedScene = std::move(found->second.scene);
                g_SceneHandles.erase(releasedScene.get());
                g_ScenesByHandle.erase(found);
            }
        }
    }

    Scene CreateScene() noexcept
    {
        const auto scene = std::make_shared<SceneImpl>();
        return Scene(RegisterScene(scene));
    }

    Scene CopyScene(Scene source) noexcept
    {
        const auto sourceScene = ResolveScene(source.GetHandle());
        if (sourceScene == nullptr) {
            return {};
        }
        const auto copy = std::make_shared<SceneImpl>();
        Scene result(RegisterScene(copy));
        copy->CopyFrom(*sourceScene);
        return result;
    }

    Scene GetActiveScene() noexcept
    {
        return g_ActiveScene;
    }

    void SetActiveScene(Scene scene) noexcept
    {
        g_ActiveScene = std::move(scene);
    }

    void UpdateActiveScene(float deltaTime) noexcept
    {
        if (const auto scene = ResolveScene(g_ActiveScene.GetHandle());
            scene != nullptr) {
            scene->Update(deltaTime);
        }
    }

    void DispatchActiveSceneGui() noexcept
    {
        if (const auto scene = ResolveScene(g_ActiveScene.GetHandle());
            scene != nullptr) {
            scene->OnGUI();
        }
    }

    void ClearSceneRegistry() noexcept
    {
        g_ActiveScene = {};
        std::unordered_map<uint64_t, SceneEntry> releasedScenes{};
        std::lock_guard lock(g_SceneRegistryMutex);
        releasedScenes = std::move(g_ScenesByHandle);
        g_SceneHandles.clear();
    }

    std::shared_ptr<GameObjectImpl> ResolveGameObjectHandle(
        SceneHandle scene,
        ObjectHandle object) noexcept
    {
        return ResolveObject(scene, object);
    }

    namespace SceneComponentAccess
    {
        uint64_t GetSceneComponentInstance(
            SceneHandle scene,
            ObjectHandle object,
            ComponentTypeId type) noexcept
        {
            auto gameObject = ResolveObject(scene, object);
            const ComponentOperations* operations = FindComponentOperations(type);
            if (gameObject == nullptr || operations == nullptr) {
                return 0;
            }
            const IComponent* component = operations->get(*gameObject);
            return component != nullptr ? component->GetInstanceId() : 0;
        }

        uint64_t AddSceneComponentInstance(
            SceneHandle scene,
            ObjectHandle object,
            ComponentTypeId type)
        {
            auto gameObject = ResolveObject(scene, object);
            const ComponentOperations* operations = FindComponentOperations(type);
            if (gameObject == nullptr || operations == nullptr ||
                !operations->add(*gameObject)) {
                return 0;
            }
            const IComponent* component = operations->get(*gameObject);
            return component != nullptr ? component->GetInstanceId() : 0;
        }

        bool RemoveSceneComponentInstance(
            SceneHandle scene,
            ObjectHandle object,
            ComponentTypeId type) noexcept
        {
            auto gameObject = ResolveObject(scene, object);
            const ComponentOperations* operations = FindComponentOperations(type);
            return gameObject != nullptr && operations != nullptr &&
                operations->remove(*gameObject);
        }
    }

    bool Scene::IsValid() const noexcept
    {
        return ResolveScene(m_Handle) != nullptr;
    }

    bool Scene::IsDirty() const noexcept
    {
        const auto scene = ResolveScene(m_Handle);
        return scene != nullptr && scene->IsDirty();
    }

    void Scene::SetDirty(bool dirty) const noexcept
    {
        if (const auto scene = ResolveScene(m_Handle); scene != nullptr) {
            scene->SetDirty(dirty);
        }
    }

    std::string_view Scene::GetFilePath() const noexcept
    {
        const auto scene = ResolveScene(m_Handle);
        return scene != nullptr
            ? std::string_view{scene->GetSceneFilePath()}
            : std::string_view{};
    }

    void Scene::SetFilePath(std::string_view filePath) const
    {
        if (const auto scene = ResolveScene(m_Handle); scene != nullptr) {
            scene->SetSceneFilePath(std::string{filePath});
        }
    }

    void Scene::Update(float deltaTime) const noexcept
    {
        if (const auto scene = ResolveScene(m_Handle); scene != nullptr) {
            scene->Update(deltaTime);
        }
    }

    void Scene::DispatchGui() const noexcept
    {
        if (const auto scene = ResolveScene(m_Handle); scene != nullptr) {
            scene->OnGUI();
        }
    }

    uint32_t Scene::GetObjectCount() const noexcept
    {
        auto scene = ResolveScene(m_Handle);
        if (scene == nullptr) {
            return 0;
        }
        const size_t count = scene->GetAllObjects().size();
        return count > std::numeric_limits<uint32_t>::max()
            ? std::numeric_limits<uint32_t>::max()
            : static_cast<uint32_t>(count);
    }

    uint32_t Scene::GetRootObjectCount() const noexcept
    {
        auto scene = ResolveScene(m_Handle);
        if (scene == nullptr) {
            return 0;
        }
        const size_t count = scene->GetRootObjects().size();
        return count > std::numeric_limits<uint32_t>::max()
            ? std::numeric_limits<uint32_t>::max()
            : static_cast<uint32_t>(count);
    }

    GameObject Scene::CreateObject(std::string_view name) const
    {
        auto scene = ResolveScene(m_Handle);
        if (scene == nullptr) {
            return {};
        }
        const ObjectID id = scene->CreateObject(std::string(name));
        const auto object = scene->GetObjectByID(id).lock();
        return object != nullptr
            ? GameObject(m_Handle, ObjectHandle{object->GetPublicHandle()})
            : GameObject{};
    }

    bool Scene::DestroyObject(ObjectHandle object) const noexcept
    {
        auto scene = ResolveScene(m_Handle);
        if (scene == nullptr || !object.IsValid()) {
            return false;
        }
        const auto gameObject = scene->GetObjectByHandle(object.value).lock();
        if (gameObject == nullptr) {
            return false;
        }
        scene->DestroyObject(gameObject->GetID());
        return true;
    }

    GameObject Scene::FindObject(ObjectHandle object) const noexcept
    {
        if (!object.IsValid() || ResolveObject(m_Handle, object) == nullptr) {
            return {};
        }
        return GameObject(m_Handle, object);
    }

    GameObject Scene::GetRootObject(uint32_t index) const noexcept
    {
        auto scene = ResolveScene(m_Handle);
        if (scene == nullptr) {
            return {};
        }
        const auto& roots = scene->GetRootObjects();
        if (index >= roots.size()) {
            return {};
        }
        auto it = roots.begin();
        std::advance(it, index);
        return *it != nullptr
            ? GameObject(m_Handle, ObjectHandle{(*it)->GetPublicHandle()})
            : GameObject{};
    }

    void Scene::VisitObjectsWithComponent(
        ComponentTypeId type,
        void* context,
        ObjectVisitor visitor) const noexcept
    {
        if (visitor == nullptr) {
            return;
        }
        const auto scene = ResolveScene(m_Handle);
        const ComponentOperations* operations = FindComponentOperations(type);
        if (scene == nullptr || operations == nullptr) {
            return;
        }
        for (const auto& [id, object] : scene->GetAllObjects()) {
            (void)id;
            if (object != nullptr && operations->get(*object) != nullptr) {
                visitor(context, m_Handle, ObjectHandle{object->GetPublicHandle()});
            }
        }
    }

    bool GameObject::IsValid() const noexcept
    {
        return ResolveObject(m_Scene, m_Object) != nullptr;
    }

    std::string_view GameObject::GetName() const noexcept
    {
        auto object = ResolveObject(m_Scene, m_Object);
        return object != nullptr ? std::string_view(object->GetName()) : std::string_view{};
    }

    std::string_view GameObject::GetTag() const noexcept
    {
        auto object = ResolveObject(m_Scene, m_Object);
        return object != nullptr ? std::string_view(object->GetTag()) : std::string_view{};
    }

    bool GameObject::IsEnabled() const noexcept
    {
        auto object = ResolveObject(m_Scene, m_Object);
        return object != nullptr && object->IsEnabled();
    }

    void GameObject::SetName(std::string_view name) const
    {
        if (auto object = ResolveObject(m_Scene, m_Object); object != nullptr) {
            object->SetName(std::string(name));
        }
    }

    void GameObject::SetTag(std::string_view tag) const
    {
        if (auto object = ResolveObject(m_Scene, m_Object); object != nullptr) {
            object->SetTag(std::string(tag));
        }
    }

    void GameObject::SetEnabled(bool enabled) const noexcept
    {
        if (auto object = ResolveObject(m_Scene, m_Object); object != nullptr) {
            object->SetEnabled(enabled);
        }
    }

    GameObject GameObject::GetParent() const noexcept
    {
        auto object = ResolveObject(m_Scene, m_Object);
        if (object == nullptr) {
            return {};
        }
        if (auto parent = object->GetParent(); parent != nullptr) {
            return GameObject(m_Scene, ObjectHandle{parent->GetPublicHandle()});
        }
        return {};
    }

    uint32_t GameObject::GetChildCount() const noexcept
    {
        auto object = ResolveObject(m_Scene, m_Object);
        if (object == nullptr) {
            return 0;
        }
        const size_t count = object->GetChildren().size();
        return count > std::numeric_limits<uint32_t>::max()
            ? std::numeric_limits<uint32_t>::max()
            : static_cast<uint32_t>(count);
    }

    GameObject GameObject::GetChild(uint32_t index) const noexcept
    {
        auto object = ResolveObject(m_Scene, m_Object);
        if (object == nullptr || index >= object->GetChildren().size()) {
            return {};
        }
        auto it = object->GetChildren().begin();
        std::advance(it, index);
        return *it != nullptr
            ? GameObject(m_Scene, ObjectHandle{(*it)->GetPublicHandle()})
            : GameObject{};
    }

    void GameObject::SetParent(GameObject parent) const noexcept
    {
        auto object = ResolveObject(m_Scene, m_Object);
        if (object == nullptr) {
            return;
        }
        auto parentObject = ResolveObject(parent.m_Scene, parent.m_Object);
        object->SetParent(parentObject);
    }
}
