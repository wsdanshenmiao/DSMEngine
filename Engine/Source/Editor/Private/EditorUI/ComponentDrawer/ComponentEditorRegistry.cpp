#include "ComponentEditorRegistry.h"

namespace DSM
{
    void ComponentEditorRegistry::Register(
        std::string_view key,
        DrawerFactory create)
    {
        if (!key.empty() && create != nullptr) {
            m_Registrations.push_back(Registration{std::string(key), create});
        }
    }
}
