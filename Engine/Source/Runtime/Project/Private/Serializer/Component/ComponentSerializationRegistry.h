#pragma once

#include <nlohmann/json.hpp>

#include <span>
#include <string_view>

namespace DSM
{
    class GameObject;
}

namespace DSM::ComponentSerialization
{
    struct ComponentSerializationOperations
    {
        std::string_view key{};
        std::span<const std::string_view> legacyKeys{};
        bool (*save)(nlohmann::json& componentJson, GameObject object) = nullptr;
        void (*load)(const nlohmann::json& componentJson, GameObject object) = nullptr;
    };

    void SaveRegisteredComponents(
        nlohmann::json& objectJson,
        GameObject object);
    void LoadRegisteredComponents(
        const nlohmann::json& objectJson,
        GameObject object);

    const ComponentSerializationOperations& GetTransformSerializationOperations() noexcept;
    const ComponentSerializationOperations& GetCameraSerializationOperations() noexcept;
    const ComponentSerializationOperations& GetLightSerializationOperations() noexcept;
    const ComponentSerializationOperations& GetMeshRendererSerializationOperations() noexcept;
    const ComponentSerializationOperations& GetNativeScriptSerializationOperations() noexcept;
}
