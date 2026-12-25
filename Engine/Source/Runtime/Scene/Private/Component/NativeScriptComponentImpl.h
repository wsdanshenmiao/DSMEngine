#pragma once

#include "Component/Component.h"
#include "ScriptableObject.h"

#include <memory>
#include <utility>

namespace DSM
{
    class NativeScriptComponentImpl : public IComponent
    {
    public:
        explicit NativeScriptComponentImpl(std::shared_ptr<GameObjectImpl> gameObject)
            : IComponent(std::move(gameObject)) {}

        NativeScriptComponentImpl(const NativeScriptComponentImpl&) = delete;
        NativeScriptComponentImpl& operator=(const NativeScriptComponentImpl&) = delete;
        NativeScriptComponentImpl(NativeScriptComponentImpl&&) noexcept = default;
        NativeScriptComponentImpl& operator=(NativeScriptComponentImpl&&) noexcept = default;

        bool IsEnabled() const noexcept { return m_Enabled; }
        void SetEnabled(bool enabled) noexcept
        {
            m_Enabled = enabled;
            SetDirty(true);
        }

        ScriptableObject* GetScript() const noexcept { return m_Script.get(); }
        void SetScript(std::unique_ptr<ScriptableObject> script)
        {
            m_Script = std::move(script);
            SetDirty(true);
        }

    private:
        bool m_Enabled = true;
        std::unique_ptr<ScriptableObject> m_Script{};
    };
}
