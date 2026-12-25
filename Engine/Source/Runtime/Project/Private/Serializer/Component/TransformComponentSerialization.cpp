#include "Serializer/Component/ComponentSerializationRegistry.h"

#include "Component/ComponentTypeIds.h"
#include "Component/TransformComponent.h"
#include "GameObject.h"
#include "Serializer/Serializer.h"

#include <array>

namespace DSM::ComponentSerialization
{
    namespace
    {
        constexpr std::array<std::string_view, 1> kLegacyKeys{
            "class DSM::TransformComponent"
        };

        bool SaveTransform(nlohmann::json& componentJson, GameObject object)
        {
            const TransformComponent component = object.GetComponent<TransformComponent>();
            if (!component.IsValid()) {
                return false;
            }
            componentJson = {
                {"position", component.GetPosition()},
                {"scale", component.GetScale()},
                {"rotation", component.GetRotation()}
            };
            return true;
        }

        void LoadTransform(const nlohmann::json& componentJson, GameObject object)
        {
            TransformComponent component = object.GetComponent<TransformComponent>();
            if (!component.IsValid()) {
                component = object.AddComponent<TransformComponent>();
            }
            component.SetPosition(componentJson.contains("position")
                ? componentJson.at("position").get<Math::Vector3>()
                : Math::Vector3{});
            component.SetScale(componentJson.contains("scale")
                ? componentJson.at("scale").get<Math::Vector3>()
                : Math::Vector3{});
            component.SetRotation(componentJson.contains("rotation")
                ? componentJson.at("rotation").get<Math::Quaternion>()
                : Math::Quaternion{});
        }
    }

    const ComponentSerializationOperations& GetTransformSerializationOperations() noexcept
    {
        static constexpr ComponentSerializationOperations operations{
            ComponentTypeIds::TransformKey,
            kLegacyKeys,
            &SaveTransform,
            &LoadTransform
        };
        return operations;
    }
}
