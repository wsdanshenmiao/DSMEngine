#include "Serializer/Component/ComponentSerializationRegistry.h"

#include "Component/CameraComponent.h"
#include "Component/ComponentTypeIds.h"
#include "GameObject.h"
#include "Serializer/Serializer.h"

#include <array>

namespace DSM::ComponentSerialization
{
    namespace
    {
        constexpr std::array<std::string_view, 1> kLegacyKeys{
            "class DSM::CameraComponent"
        };

        bool SaveCamera(nlohmann::json& componentJson, GameObject object)
        {
            const CameraComponent component = object.GetComponent<CameraComponent>();
            if (!component.IsValid()) {
                return false;
            }
            componentJson = {
                {"fovY", component.GetFovY()},
                {"nearZ", component.GetNearZ()},
                {"farZ", component.GetFarZ()},
                {"reversedZ", component.IsReversedZ()}
            };
            return true;
        }

        void LoadCamera(const nlohmann::json& componentJson, GameObject object)
        {
            CameraComponent component = object.GetComponent<CameraComponent>();
            if (!component.IsValid()) {
                component = object.AddComponent<CameraComponent>();
            }
            component.SetFovY(componentJson.value("fovY", 0.0f));
            component.SetNearZ(componentJson.value("nearZ", 0.0f));
            component.SetFarZ(componentJson.value("farZ", 0.0f));
            component.SetReversedZ(componentJson.value("reversedZ", false));
        }
    }

    const ComponentSerializationOperations& GetCameraSerializationOperations() noexcept
    {
        static constexpr ComponentSerializationOperations operations{
            ComponentTypeIds::CameraKey,
            kLegacyKeys,
            &SaveCamera,
            &LoadCamera
        };
        return operations;
    }
}
