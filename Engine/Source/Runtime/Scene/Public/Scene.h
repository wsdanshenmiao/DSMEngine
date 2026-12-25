#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "Component/ComponentHandle.h"
#include "GameObject.h"

#include <cstdint>
#include <string_view>
#include <type_traits>
#include <utility>

namespace DSM
{
    namespace SceneHandleRuntime
    {
        DSM_SCENE_API void Acquire(SceneHandle handle) noexcept;
        DSM_SCENE_API void Release(SceneHandle handle) noexcept;
    }

    class DSM_SCENE_API Scene
    {
    public:
        using ObjectVisitor = void (*)(void* context, SceneHandle scene, ObjectHandle object);

        Scene() = default;
        explicit Scene(SceneHandle handle) noexcept : m_Handle(handle)
        {
            SceneHandleRuntime::Acquire(m_Handle);
        }
        Scene(const Scene& other) noexcept : m_Handle(other.m_Handle)
        {
            SceneHandleRuntime::Acquire(m_Handle);
        }
        Scene(Scene&& other) noexcept : m_Handle(other.m_Handle)
        {
            other.m_Handle = {};
        }
        Scene& operator=(const Scene& other) noexcept
        {
            if (this != &other) {
                SceneHandleRuntime::Release(m_Handle);
                m_Handle = other.m_Handle;
                SceneHandleRuntime::Acquire(m_Handle);
            }
            return *this;
        }
        Scene& operator=(Scene&& other) noexcept
        {
            if (this != &other) {
                SceneHandleRuntime::Release(m_Handle);
                m_Handle = other.m_Handle;
                other.m_Handle = {};
            }
            return *this;
        }
        ~Scene()
        {
            SceneHandleRuntime::Release(m_Handle);
        }

        bool IsValid() const noexcept;
        SceneHandle GetHandle() const noexcept { return m_Handle; }
        bool IsDirty() const noexcept;
        void SetDirty(bool dirty) const noexcept;
        std::string_view GetFilePath() const noexcept;
        void SetFilePath(std::string_view filePath) const;
        void Update(float deltaTime) const noexcept;
        void DispatchGui() const noexcept;
        uint32_t GetObjectCount() const noexcept;
        uint32_t GetRootObjectCount() const noexcept;

        GameObject CreateObject(std::string_view name = {}) const;
        bool DestroyObject(ObjectHandle object) const noexcept;
        GameObject FindObject(ObjectHandle object) const noexcept;
        GameObject GetRootObject(uint32_t index) const noexcept;
        void VisitObjectsWithComponent(
            ComponentTypeId type,
            void* context,
            ObjectVisitor visitor) const noexcept;

        template <SceneComponent T, typename Func>
        void ForEachObjectWithComponent(Func&& function) const
        {
            using Callback = std::remove_reference_t<Func>;
            Callback callback = std::forward<Func>(function);
            VisitObjectsWithComponent(T::TypeId, &callback,
                +[](void* context, SceneHandle scene, ObjectHandle object) {
                (*static_cast<Callback*>(context))(GameObject(scene, object));
            });
        }

    private:
        SceneHandle m_Handle{};
    };

    DSM_SCENE_API Scene CreateScene() noexcept;
    DSM_SCENE_API Scene CopyScene(Scene source) noexcept;
    DSM_SCENE_API Scene GetActiveScene() noexcept;
    DSM_SCENE_API void SetActiveScene(Scene scene) noexcept;
    DSM_SCENE_API void UpdateActiveScene(float deltaTime) noexcept;
    DSM_SCENE_API void DispatchActiveSceneGui() noexcept;
    DSM_SCENE_API void ClearSceneRegistry() noexcept;
}
