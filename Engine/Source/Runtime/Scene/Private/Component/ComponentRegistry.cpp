#include "Component/ComponentRegistry.h"

#include "Component/Component.h"
#include "Object/GameObjectImpl.h"

#include <array>

namespace DSM
{
    namespace
    {
        const std::array<const ComponentOperations*, 5> kComponentOperations{{
            &GetTransformComponentOperations(),
            &GetCameraComponentOperations(),
            &GetMeshRendererComponentOperations(),
            &GetLightComponentOperations(),
            &GetNativeScriptComponentOperations()
        }};
    }

    const ComponentOperations* FindComponentOperations(ComponentTypeId typeId) noexcept
    {
        for (const ComponentOperations* operations : kComponentOperations) {
            if (operations != nullptr && operations->typeId.IsValid() &&
                operations->typeId == typeId) {
                return operations;
            }
        }
        return nullptr;
    }

    void CopyRegisteredComponents(
        GameObjectImpl& destination,
        const GameObjectImpl& source)
    {
        for (const ComponentOperations* operations : kComponentOperations) {
            if (operations->get(source) == nullptr) {
                (void)operations->remove(destination);
            }
        }
        for (const ComponentOperations* operations : kComponentOperations) {
            if (operations->get(source) != nullptr &&
                operations->get(destination) == nullptr) {
                (void)operations->add(destination);
            }
        }
        for (const ComponentOperations* operations : kComponentOperations) {
            if (operations->get(source) != nullptr) {
                operations->copy(destination, source);
            }
        }
    }
}
