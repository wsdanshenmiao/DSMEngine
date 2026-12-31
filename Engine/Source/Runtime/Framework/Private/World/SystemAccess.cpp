#include "System.h"

#include "World/WorldState.h"
#include "World/WorldTable.h"

namespace DSM {
bool RegisterDataSystem(WorldHandle world, SystemDescriptor descriptor)
{
    WorldState* state = GetWorldTable().Resolve(world);
    return state != nullptr && state->RegisterDataSystem(std::move(descriptor));
}

bool RegisterStructuralSystem(WorldHandle world, StructuralSystemDescriptor descriptor)
{
    WorldState* state = GetWorldTable().Resolve(world);
    return state != nullptr && state->RegisterStructuralSystem(std::move(descriptor));
}
} // namespace DSM
