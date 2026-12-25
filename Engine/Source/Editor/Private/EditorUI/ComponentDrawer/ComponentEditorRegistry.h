#pragma once

#include "ComponentDrawer.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace DSM
{
    class ComponentEditorRegistry
    {
    public:
        using DrawerFactory = std::unique_ptr<IComponentDrawer> (*)();

        struct Registration
        {
            std::string key{};
            DrawerFactory create{};
        };

        void Register(std::string_view key, DrawerFactory create);
        const std::vector<Registration>& GetRegistrations() const noexcept
        {
            return m_Registrations;
        }

    private:
        std::vector<Registration> m_Registrations{};
    };

    void RegisterBuiltInComponentEditors(ComponentEditorRegistry& registry);
}
