#include "SceneImpl.h"
#include "Object/GameObjectImpl.h"
#include "Component/ComponentRegistry.h"
#include "Component/NativeScriptComponentImpl.h"
#include "ScriptableObject.h"
#include "Component/TransformComponentImpl.h"
#include "Macro.h"

#include <atomic>
#include <stack>

namespace DSM {
    SceneImpl::~SceneImpl()
    {
        m_Registry.clear();
        m_Objects.clear();
        m_ObjectHandles.clear();
        m_RootObjects.clear();
    }

    SceneImpl::SceneImpl(const SceneImpl &src)
        :m_Registry(), m_Objects(), m_ObjectHandles(), m_RootObjects()
    {
        CopyScene(*this, src);
    }

    SceneImpl &SceneImpl::operator=(const SceneImpl &src)
    {
        if (this == &src) {
            return *this;
        }
        CopyScene(*this, src);
        return *this;
    }

    SceneImpl::SceneImpl(SceneImpl &&other)
        :m_Registry(), m_Objects(), m_ObjectHandles(), m_RootObjects()
    {
        CopyScene(*this, other);
    }

    SceneImpl &SceneImpl::operator=(SceneImpl &&other)
    {
        if (this == &other) {
            return *this;
        }
        CopyScene(*this, other);
        return *this;
    }

    void SceneImpl::Update(float deltaTime)
    {
        m_Registry.view<NativeScriptComponentImpl>().each(
            [this](entt::entity entity, NativeScriptComponentImpl& script) {
            auto scriptInstance = script.GetScript();
            if(scriptInstance == nullptr){
                return;
            }
            scriptInstance->OnUpdate();
            });
    }

    void SceneImpl::OnGUI()
    {
        m_Registry.view<NativeScriptComponentImpl>().each(
            [this](entt::entity entity, NativeScriptComponentImpl& script) {
            auto scriptInstance = script.GetScript();
            if(scriptInstance == nullptr){
                return;
            }
            scriptInstance->OnGUI();
            });
    }

    const std::weak_ptr<GameObjectImpl> SceneImpl::GetObjectByID(ObjectID objectID) const
    {
        if(auto it = m_Objects.find(objectID); it != m_Objects.end()){
            return it->second;
        }
        else{
            return {};
        }
    }

    std::weak_ptr<GameObjectImpl> SceneImpl::GetObjectByID(ObjectID objectID)
    {
        if(auto it = m_Objects.find(objectID); it != m_Objects.end()){
            m_IsDirty = true;
            return it->second;
        }
        else{
            return {};
        }
    }

    std::weak_ptr<GameObjectImpl> SceneImpl::GetObjectByHandle(uint64_t objectHandle) const
    {
        if (objectHandle == 0) {
            return {};
        }
        if (auto it = m_ObjectHandles.find(objectHandle); it != m_ObjectHandles.end()) {
            return it->second;
        }
        return {};
    }

    ObjectID SceneImpl::CreateObject(const std::string &name)
    {
        ObjectID id = m_Registry.create();
        static std::atomic<uint64_t> nextObjectHandle{1};
        const uint64_t publicHandle = nextObjectHandle.fetch_add(
            1, std::memory_order_relaxed);
        auto object = std::make_shared<GameObjectImpl>(id, publicHandle, this);
        DSM_CORE_ASSERT(object != nullptr);
        object->SetName(name.empty() ? "GameObject" : name);
        object->AddComponent<TransformComponentImpl>();
        m_Objects[id] = object;
        m_ObjectHandles[publicHandle] = object;

        m_RootObjects.insert(object);

        m_IsDirty = true;
        return id;
    }

    void SceneImpl::DestroyObject(ObjectID objectID)
    {
        if(!m_Objects.contains(objectID))
            return;

        auto obj = m_Objects[objectID];
        // 递归销毁子对象
        std::vector<std::shared_ptr<GameObjectImpl>> nodes{};
        std::stack<std::shared_ptr<GameObjectImpl>> toDestroy{};
        toDestroy.push(obj);
        while(!std::empty(toDestroy)){
            auto current = toDestroy.top();
            toDestroy.pop();
            nodes.push_back(current);
            for(auto& child : current->GetChildren()){
                toDestroy.push(child);
            }
        }

        for(auto& node : nodes | std::views::reverse){
            if(auto parent = node->GetParent()){
                parent->RemoveChild(node);
            }
            m_RootObjects.erase(node);
            m_ObjectHandles.erase(node->GetPublicHandle());
            m_Objects.erase(node->GetID());
            m_Registry.destroy(node->GetID());
        }

        m_IsDirty = true;
    }

    void SceneImpl::CopyScene(SceneImpl &dest, const SceneImpl &src)
    {
        dest.m_Registry.clear();
        dest.m_Objects.clear();
        dest.m_ObjectHandles.clear();
        dest.m_RootObjects.clear();

        // 新场景与旧场景的对象ID映射表
        std::unordered_map<ObjectID, ObjectID> idMap;
        src.TraverseAllEntity([&src, &dest, &idMap](entt::entity entity) {
            if(auto it = src.m_Objects.find(entity); it != src.m_Objects.end()){
                auto oldGameObject = it->second;
                auto obj = dest.GetObjectByID(dest.CreateObject()).lock();
                obj->SetEnabled(oldGameObject->IsEnabled());
                obj->SetName(oldGameObject->GetName());
                obj->SetTag(oldGameObject->GetTag());
                idMap[entity] = obj->GetID();
            }
        });

        for (const auto& [sourceID, destinationID] : idMap) {
            auto sourceObject = src.GetObjectByID(sourceID).lock();
            auto destinationObject = dest.GetObjectByID(destinationID).lock();
            if (sourceObject != nullptr && destinationObject != nullptr) {
                CopyRegisteredComponents(*destinationObject, *sourceObject);
            }
        }

        // 根据映射关系复制父子关系
        for (const auto& [srcID, dstID] : idMap) {
            auto srcObj = src.GetObjectByID(srcID).lock();
            auto dstObj = dest.GetObjectByID(dstID).lock();
            if (srcObj == nullptr || dstObj == nullptr) continue;

            auto srcParent = srcObj->GetParent();
            if (srcParent == nullptr) {
                dstObj->SetParent(nullptr);
                continue;
            }

            auto parentIt = idMap.find(srcParent->GetID());
            if (parentIt == idMap.end()) {
                dstObj->SetParent(nullptr);
                continue;
            }
            auto dstParent = dest.GetObjectByID(parentIt->second).lock();
            dstObj->SetParent(dstParent);
        }
    }
}
