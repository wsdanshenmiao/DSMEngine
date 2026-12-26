#include "Component/ComponentFacade.h"
#include "Component/ComponentRegistry.h"
#include "Component/NativeScriptComponent.h"
#include "Component/NativeScriptComponentImpl.h"
#include "Component/NativeScriptRegistry.h"
#include "GameObject.h"
#include "Object/GameObjectImpl.h"

#include <string>

namespace DSM
{
    void NativeScriptComponentImpl::SetEnabled(bool enabled) noexcept
    {
        if (m_Enabled == enabled) {
            return;
        }
        m_Enabled = enabled;
        if (m_Script != nullptr) {
            m_Script->SetEnabledInternal(enabled);
        }
        SetDirty(true);
    }

    void NativeScriptComponentImpl::SetScript(
        std::unique_ptr<NativeScript> script,
        std::string scriptType)
    {
        ClearScript();
        if (script == nullptr) {
            SetDirty(true);
            return;
        }
        m_ScriptType = std::move(scriptType);
        m_Script = std::move(script);
        m_Script->Attach(m_Enabled);
        SetDirty(true);
    }

    void NativeScriptComponentImpl::Update(float deltaTime)
    {
        if (!m_Enabled || m_Script == nullptr) {
            return;
        }
        if (const auto owner = GetGameObject(); owner != nullptr && !owner->IsEnabled()) {
            return;
        }
        m_Script->Tick(deltaTime);
    }

    void NativeScriptComponentImpl::OnGUI()
    {
        if (m_Enabled && m_Script != nullptr) {
            m_Script->DrawGui();
        }
    }

    bool NativeScriptComponent::IsValid() const noexcept
    {
        return ResolveComponentFacade<NativeScriptComponentImpl>(m_Handle) != nullptr;
    }

    bool NativeScriptComponent::IsEnabled() const noexcept
    {
        if (auto component = ResolveComponentFacade<NativeScriptComponentImpl>(m_Handle)) {
            return component->IsEnabled();
        }
        return false;
    }

    void NativeScriptComponent::SetEnabled(bool enabled) noexcept
    {
        if (auto component = ResolveComponentFacade<NativeScriptComponentImpl>(m_Handle)) {
            component->SetEnabled(enabled);
        }
    }

    bool NativeScriptComponent::IsBound() const noexcept
    {
        if (auto component = ResolveComponentFacade<NativeScriptComponentImpl>(m_Handle)) {
            return component->GetScript() != nullptr;
        }
        return false;
    }

    std::string NativeScriptComponent::GetScriptType() const
    {
        if (auto component = ResolveComponentFacade<NativeScriptComponentImpl>(m_Handle)) {
            return component->GetScriptType();
        }
        return {};
    }

    bool NativeScriptComponent::Bind(std::string_view scriptType)
    {
        auto component = ResolveComponentFacade<NativeScriptComponentImpl>(m_Handle);
        if (component == nullptr) {
            return false;
        }
        const NativeScriptFactory factory = FindNativeScriptFactory(scriptType);
        if (factory == nullptr) {
            component->SetUnboundScriptType(std::string{scriptType});
            return false;
        }
        try {
            std::unique_ptr<NativeScript> script =
                factory(GameObject(m_Handle.scene, m_Handle.object));
            if (script == nullptr) {
                component->SetUnboundScriptType(std::string{scriptType});
                return false;
            }
            component->SetScript(std::move(script), std::string{scriptType});
            return true;
        }
        catch (...) {
            component->SetUnboundScriptType(std::string{scriptType});
            return false;
        }
    }

    void NativeScriptComponent::Unbind()
    {
        if (auto component = ResolveComponentFacade<NativeScriptComponentImpl>(m_Handle)) {
            component->SetScript(nullptr, {});
        }
    }

    namespace
    {
        const IComponent* GetNativeScript(const GameObjectImpl& object) noexcept
        {
            return object.GetComponent<NativeScriptComponentImpl>();
        }

        bool AddNativeScript(GameObjectImpl& object)
        {
            if (!object.HasComponent<NativeScriptComponentImpl>()) {
                object.AddComponent<NativeScriptComponentImpl>();
            }
            return object.HasComponent<NativeScriptComponentImpl>();
        }

        bool RemoveNativeScript(GameObjectImpl& object) noexcept
        {
            return object.RemoveComponent<NativeScriptComponentImpl>();
        }

        void CopyNativeScript(GameObjectImpl& destination, const GameObjectImpl& source)
        {
            auto* sourceComponent = source.GetComponent<NativeScriptComponentImpl>();
            auto* destinationComponent = destination.GetComponent<NativeScriptComponentImpl>();
            if (sourceComponent != nullptr && destinationComponent != nullptr) {
                destinationComponent->SetEnabled(sourceComponent->IsEnabled());
                destinationComponent->SetScript(nullptr, {});
                const std::string& scriptType = sourceComponent->GetScriptType();
                if (!scriptType.empty()) {
                    const NativeScriptFactory factory = FindNativeScriptFactory(scriptType);
                    if (factory != nullptr) {
                        try {
                            std::unique_ptr<NativeScript> script =
                                factory(GameObject(
                                    destination.GetSceneHandle(),
                                    ObjectHandle{destination.GetPublicHandle()}));
                            if (script != nullptr) {
                                destinationComponent->SetScript(
                                    std::move(script),
                                    scriptType);
                            }
                            else {
                                destinationComponent->SetUnboundScriptType(scriptType);
                            }
                        }
                        catch (...) {
                            destinationComponent->SetUnboundScriptType(scriptType);
                        }
                    }
                    else {
                        destinationComponent->SetUnboundScriptType(scriptType);
                    }
                }
            }
        }
    }

    const ComponentOperations& GetNativeScriptComponentOperations() noexcept
    {
        static constexpr ComponentOperations operations{
            NativeScriptComponent::TypeId,
            &GetNativeScript,
            &AddNativeScript,
            &RemoveNativeScript,
            &CopyNativeScript
        };
        return operations;
    }
}
