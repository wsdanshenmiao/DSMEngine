#pragma once

#include "Component/Component.h"
#include "Component/NativeScript.h"

#include <memory>
#include <string>
#include <utility>

namespace DSM
{
    class NativeScriptComponentImpl : public IComponent
    {
    public:
        explicit NativeScriptComponentImpl(std::shared_ptr<GameObjectImpl> gameObject)
            : IComponent(std::move(gameObject)) {}

        ~NativeScriptComponentImpl()
        {
            ClearScript();
        }

        NativeScriptComponentImpl(const NativeScriptComponentImpl&) = delete;
        NativeScriptComponentImpl& operator=(const NativeScriptComponentImpl&) = delete;
        NativeScriptComponentImpl(NativeScriptComponentImpl&& other) noexcept
            : IComponent(std::move(other))
            , m_Enabled(other.m_Enabled)
            , m_ScriptType(std::move(other.m_ScriptType))
            , m_Script(std::move(other.m_Script))
        {
            other.m_Enabled = false;
            other.m_ScriptType.clear();
        }
        NativeScriptComponentImpl& operator=(NativeScriptComponentImpl&& other) noexcept
        {
            if (this != &other) {
                ClearScript();
                IComponent::operator=(std::move(other));
                m_Enabled = other.m_Enabled;
                m_ScriptType = std::move(other.m_ScriptType);
                m_Script = std::move(other.m_Script);
                other.m_Enabled = false;
                other.m_ScriptType.clear();
            }
            return *this;
        }

        bool IsEnabled() const noexcept { return m_Enabled; }
        void SetEnabled(bool enabled) noexcept;

        NativeScript* GetScript() const noexcept { return m_Script.get(); }
        const std::string& GetScriptType() const noexcept { return m_ScriptType; }
        void SetUnboundScriptType(std::string scriptType)
        {
            ClearScript();
            m_ScriptType = std::move(scriptType);
            SetDirty(true);
        }
        void SetScript(std::unique_ptr<NativeScript> script, std::string scriptType);
        void Update(float deltaTime);
        void OnGUI();

    private:
        void ClearScript()
        {
            if (m_Script != nullptr) {
                m_Script->Destroy();
                m_Script.reset();
            }
            m_ScriptType.clear();
        }

        bool m_Enabled = true;
        std::string m_ScriptType{};
        std::unique_ptr<NativeScript> m_Script{};
    };
}
