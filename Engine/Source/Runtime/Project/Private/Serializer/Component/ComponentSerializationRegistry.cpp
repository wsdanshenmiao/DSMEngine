#include "Serializer/Component/ComponentSerializationRegistry.h"

#include "GameObject.h"

#include <array>
#include <utility>

namespace DSM::ComponentSerialization
{
    namespace
    {
        const std::array<const ComponentSerializationOperations*, 5> kSerializers{{
            &GetTransformSerializationOperations(),
            &GetCameraSerializationOperations(),
            &GetLightSerializationOperations(),
            &GetMeshRendererSerializationOperations(),
            &GetNativeScriptSerializationOperations()
        }};
    }

    void SaveRegisteredComponents(
        nlohmann::json& objectJson,
        GameObject object)
    {
        nlohmann::json components = nlohmann::json::object();
        for (const ComponentSerializationOperations* operations : kSerializers) {
            nlohmann::json componentJson;
            if (operations != nullptr && operations->save(componentJson, object)) {
                components[std::string(operations->key)] = std::move(componentJson);
            }
        }
        if (!components.empty()) {
            objectJson["components"] = std::move(components);
        }
    }

    void LoadRegisteredComponents(
        const nlohmann::json& objectJson,
        GameObject object)
    {
        const nlohmann::json* components = nullptr;
        if (objectJson.contains("components") &&
            objectJson.at("components").is_object()) {
            components = &objectJson.at("components");
        }

        for (const ComponentSerializationOperations* operations : kSerializers) {
            if (operations == nullptr) {
                continue;
            }
            if (components != nullptr) {
                const auto found = components->find(operations->key);
                if (found != components->end()) {
                    operations->load(*found, object);
                    continue;
                }
            }
            for (const std::string_view legacyKey : operations->legacyKeys) {
                const auto found = objectJson.find(legacyKey);
                if (found != objectJson.end()) {
                    operations->load(*found, object);
                    break;
                }
            }
        }
    }
}
