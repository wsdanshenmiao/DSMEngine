#include "Component/ComponentFacade.h"
#include "Component/ComponentRegistry.h"
#include "Component/NativeScriptComponent.h"
#include "Component/NativeScriptComponentImpl.h"
#include "Object/GameObjectImpl.h"

namespace DSM
{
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

        void CopyNativeScript(GameObjectImpl& destination, const GameObjectImpl& source) noexcept
        {
            auto* sourceComponent = source.GetComponent<NativeScriptComponentImpl>();
            auto* destinationComponent = destination.GetComponent<NativeScriptComponentImpl>();
            if (sourceComponent != nullptr && destinationComponent != nullptr) {
                destinationComponent->SetEnabled(sourceComponent->IsEnabled());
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
