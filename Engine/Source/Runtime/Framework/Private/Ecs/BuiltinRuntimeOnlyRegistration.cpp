#include "ComponentRegistration.h"
#include "Component/Hierarchy.h"
#include "Component/Transform.h"

namespace {
struct BuiltinRuntimeSchemaRegistrar
{
    BuiltinRuntimeSchemaRegistrar()
    {
        DSM::ComponentRegistration::Detail::RegisterRuntimeOnlySchema<DSM::Hierarchy>(
            DSM_MODULE_ID,
            "Hierarchy");
        DSM::ComponentRegistration::Detail::RegisterRuntimeOnlySchema<DSM::WorldTransformData>(
            DSM_MODULE_ID,
            "WorldTransform");
    }
};

const BuiltinRuntimeSchemaRegistrar g_BuiltinRuntimeSchemaRegistrar{};
} // namespace
