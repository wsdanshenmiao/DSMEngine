#include "Serializer/Component/ComponentSerializationRegistry.h"

#include "Component/ComponentTypeIds.h"
#include "Component/NativeScriptComponent.h"
#include "GameObject.h"
#include "Macro.h"
#include "Serializer/Serializer.h"

#include <array>

namespace DSM::ComponentSerialization
{
    namespace
    {
        constexpr std::array<std::string_view, 1> kLegacyKeys{
            "class DSM::NativeScript"
        };

        bool SaveNativeScript(nlohmann::json& componentJson, GameObject object)
        {
            const NativeScriptComponent component =
                object.GetComponent<NativeScriptComponent>();
            if (!component.IsValid()) {
                return false;
            }
            componentJson = {
                {"enabled", component.IsEnabled()},
                {"scriptType", component.GetScriptType()}
            };
            return true;
        }

        void LoadNativeScript(const nlohmann::json& componentJson, GameObject object)
        {
            NativeScriptComponent component =
                object.GetComponent<NativeScriptComponent>();
            if (!component.IsValid()) {
                component = object.AddComponent<NativeScriptComponent>();
            }
            if (componentJson.contains("enabled")) {
                component.SetEnabled(componentJson.at("enabled").get<bool>());
            }
            if (componentJson.contains("scriptType") &&
                componentJson.at("scriptType").is_string()) {
                const std::string scriptType =
                    componentJson.at("scriptType").get<std::string>();
                if (!scriptType.empty() && !component.Bind(scriptType)) {
                    DSM_CORE_WARN(
                        "无法绑定原生脚本 {}：对象 {} 保持未绑定",
                        scriptType,
                        object.GetName());
                }
            }
        }
    }

    const ComponentSerializationOperations& GetNativeScriptSerializationOperations() noexcept
    {
        static constexpr ComponentSerializationOperations operations{
            ComponentTypeIds::NativeScriptKey,
            kLegacyKeys,
            &SaveNativeScript,
            &LoadNativeScript
        };
        return operations;
    }
}
