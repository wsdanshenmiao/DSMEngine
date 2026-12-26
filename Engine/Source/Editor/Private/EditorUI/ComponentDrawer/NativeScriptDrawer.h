#pragma once
#ifndef __NATIVE_SCRIPT_DRAWER_H__
#define __NATIVE_SCRIPT_DRAWER_H__

#include "ComponentDrawer.h"
#include "Component/NativeScriptComponent.h"

namespace DSM
{
    struct NativeScriptDrawer : public IComponentDrawer
    {
        bool CanDraw(const GameObject& object) override
        {
            return object.HasComponent<NativeScriptComponent>();
        }

        const char* GetName() override { return "Native Script"; }

        bool HasEnableToggle(const GameObject& object) override
        {
            return object.HasComponent<NativeScriptComponent>();
        }

        bool GetEnabled(const GameObject& object) override
        {
            return object.HasComponent<NativeScriptComponent>()
                ? object.GetComponent<NativeScriptComponent>().IsEnabled()
                : true;
        }

        void SetEnabled(const GameObject& object, bool enabled) override
        {
            if (object.HasComponent<NativeScriptComponent>()) {
                object.GetComponent<NativeScriptComponent>().SetEnabled(enabled);
            }
        }

        void DrawUI(const GameObject& object) override
        {
            ImGui::Separator();
            ImGui::Text("Script");
            if (object.HasComponent<NativeScriptComponent>()) {
                const NativeScriptComponent component =
                    object.GetComponent<NativeScriptComponent>();
                const std::string scriptType = component.GetScriptType();
                const std::string displayType = scriptType.empty()
                    ? std::string{"None"}
                    : (component.IsBound()
                        ? scriptType
                        : scriptType + " (未绑定)");
                ImGui::TextDisabled("Type: %s", displayType.c_str());
            }
            else {
                ImGui::TextDisabled("Type: None");
            }
        }

        void AddComponent(const GameObject& object) override
        {
            (void)object.AddComponent<NativeScriptComponent>();
        }

        void RemoveComponent(const GameObject& object) override
        {
            (void)object.RemoveComponent<NativeScriptComponent>();
        }
    };
}

#endif
