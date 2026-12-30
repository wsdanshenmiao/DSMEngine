#include "ComponentRegistration.h"
#include "Component/Hierarchy.h"
#include "Component/Transform.h"

namespace
{
    struct BuiltinRuntimeSchemaRegistrar
    {
        BuiltinRuntimeSchemaRegistrar()
        {
            DSM::ComponentRegistration::Detail::RegisterRuntimeOnlySchema<
                DSM::Hierarchy>("DSMEngineRuntime", "Hierarchy");
            DSM::ComponentRegistration::Detail::RegisterRuntimeOnlySchema<
                DSM::WorldTransformData>("DSMEngineRuntime", "WorldTransform");
        }
    };

    const BuiltinRuntimeSchemaRegistrar g_BuiltinRuntimeSchemaRegistrar{};
}
