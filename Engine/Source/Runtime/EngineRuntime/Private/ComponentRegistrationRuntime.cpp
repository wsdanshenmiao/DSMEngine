#include "ComponentRegistration.h"
#include "ComponentSchemaCatalog.h"

namespace DSM::ComponentRegistration::Detail {
ComponentSchemaRegistrationResult RegisterComponentSchema(ComponentSchemaDescriptor descriptor)
{
    return Runtime::Detail::ComponentSchemaCatalog::Get().Register(std::move(descriptor));
}
} // namespace DSM::ComponentRegistration::Detail
