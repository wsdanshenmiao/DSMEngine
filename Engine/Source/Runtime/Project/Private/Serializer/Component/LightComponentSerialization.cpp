#include "Serializer/Component/ComponentSerializationRegistry.h"

#include "Component/ComponentTypeIds.h"
#include "Component/Light.h"
#include "GameObject.h"
#include "Serializer/Serializer.h"

#include <array>

namespace DSM::ComponentSerialization
{
    namespace
    {
        constexpr std::array<std::string_view, 1> kLegacyKeys{
            "class DSM::Light"
        };

        bool SaveLight(nlohmann::json& componentJson, GameObject object)
        {
            const Light component = object.GetComponent<Light>();
            if (!component.IsValid()) {
                return false;
            }
            componentJson = {
                {"type", component.GetType()},
                {"color", component.GetColor()},
                {"direction", component.GetDirection()},
                {"position", component.GetPosition()},
                {"range", component.GetRange()},
                {"innerAngle", component.GetInnerAngle()},
                {"outerAngle", component.GetOuterAngle()}
            };
            return true;
        }

        void LoadLight(const nlohmann::json& componentJson, GameObject object)
        {
            Light component = object.GetComponent<Light>();
            if (!component.IsValid()) {
                component = object.AddComponent<Light>();
            }
            component.SetType(componentJson.contains("type")
                ? componentJson.at("type").get<LightType>()
                : LightType::Directional);
            component.SetColor(componentJson.contains("color")
                ? componentJson.at("color").get<Math::Vector4>()
                : Math::Vector4{});
            component.SetDirection(componentJson.contains("direction")
                ? componentJson.at("direction").get<Math::Vector3>()
                : Math::Vector3{});
            component.SetPosition(componentJson.contains("position")
                ? componentJson.at("position").get<Math::Vector3>()
                : Math::Vector3{});
            component.SetRange(componentJson.value("range", 0.0f));
            component.SetInnerAngle(componentJson.value("innerAngle", 0.0f));
            component.SetOuterAngle(componentJson.value("outerAngle", 0.0f));
        }
    }

    const ComponentSerializationOperations& GetLightSerializationOperations() noexcept
    {
        static constexpr ComponentSerializationOperations operations{
            ComponentTypeIds::LightKey,
            kLegacyKeys,
            &SaveLight,
            &LoadLight
        };
        return operations;
    }
}
