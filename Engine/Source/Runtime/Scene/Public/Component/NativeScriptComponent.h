#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "ComponentTypeIds.h"
#include "Component/NativeScript.h"

#include <string>
#include <string_view>

namespace DSM
{
    class DSM_SCENE_API NativeScriptComponent
    {
    public:
        static constexpr ComponentTypeId TypeId = ComponentTypeIds::NativeScript;

        NativeScriptComponent() = default;

        bool IsValid() const noexcept;
        bool IsEnabled() const noexcept;
        void SetEnabled(bool enabled) noexcept;
        bool IsBound() const noexcept;
        std::string GetScriptType() const;
        bool Bind(std::string_view scriptType);
        void Unbind();

    private:
        friend class GameObject;
        explicit NativeScriptComponent(ComponentHandle handle) noexcept
            : m_Handle(handle) {}

        ComponentHandle m_Handle{};
    };
}
