#pragma once

#include "DSM/Engine/ModuleExport.h"

#include <memory>
#include <string_view>
#include <functional>

namespace DSM
{
    class GameObject;

    class DSM_SCENE_API NativeScript
    {
    public:
        NativeScript() = default;
        virtual ~NativeScript() = default;

        NativeScript(const NativeScript&) = delete;
        NativeScript& operator=(const NativeScript&) = delete;

        bool IsEnabled() const noexcept { return m_Enabled; }

    protected:
        virtual void OnAwake() {}
        virtual void OnEnable() {}
        virtual void OnStart() {}
        virtual void OnUpdate(float deltaTime) {}
        virtual void OnGUI() {}
        virtual void OnDisable() {}
        virtual void OnDestroy() {}

    private:
        friend class NativeScriptComponentImpl;

        void Attach(bool enabled);
        void Tick(float deltaTime);
        void DrawGui();
        void SetEnabledInternal(bool enabled);
        void Destroy();

        bool m_Enabled = false;
        bool m_Started = false;
        bool m_Destroyed = false;
    };

    using NativeScriptFactory = std::function<std::unique_ptr<NativeScript>(GameObject)>;

    DSM_SCENE_API bool RegisterNativeScript(
        std::string_view scriptType,
        NativeScriptFactory factory);
    DSM_SCENE_API bool UnregisterNativeScript(std::string_view scriptType);
    DSM_SCENE_API bool IsNativeScriptRegistered(std::string_view scriptType);
}
