#pragma once

#include "Component/ComponentHandle.h"

namespace DSM
{
    class IComponent;
    class GameObjectImpl;

    struct ComponentOperations
    {
        ComponentTypeId typeId{};
        const IComponent* (*get)(const GameObjectImpl& object) noexcept = nullptr;
        bool (*add)(GameObjectImpl& object) = nullptr;
        bool (*remove)(GameObjectImpl& object) noexcept = nullptr;
        void (*copy)(GameObjectImpl& destination, const GameObjectImpl& source) = nullptr;
    };

    const ComponentOperations* FindComponentOperations(ComponentTypeId typeId) noexcept;
    void CopyRegisteredComponents(
        GameObjectImpl& destination,
        const GameObjectImpl& source);

    const ComponentOperations& GetTransformComponentOperations() noexcept;
    const ComponentOperations& GetCameraComponentOperations() noexcept;
    const ComponentOperations& GetMeshRendererComponentOperations() noexcept;
    const ComponentOperations& GetLightComponentOperations() noexcept;
    const ComponentOperations& GetNativeScriptComponentOperations() noexcept;
}
