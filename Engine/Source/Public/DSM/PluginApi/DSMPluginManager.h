#pragma once

#include "DSM/Engine/DSMEngineRuntimeApi.h"
#include "DSM/PluginApi/DSMPluginApi.h"

#include <stdint.h>

namespace DSM
{
    class DSM_RUNTIME_API DSMPluginManager final
    {
    public:
        DSMPluginManager();
        ~DSMPluginManager();
        DSMPluginManager(const DSMPluginManager&) = delete;
        DSMPluginManager& operator=(const DSMPluginManager&) = delete;

        bool LoadRoots(
            const wchar_t* const* roots,
            uint32_t rootCount,
            uint32_t hostMask,
            const wchar_t* onlyPluginId = nullptr);

        bool Unload();
        bool IsLoaded() const;
        const char* LastError() const;

        uint32_t GetPluginCount() const;
        const char* GetPluginId(uint32_t index) const;

        uint32_t GetPanelCount() const;
        bool GetPanel(uint32_t index, DSMPluginPanelInfoV1& panel) const;
        bool InvokePanel(uint32_t index, const DSMEditorUiContextV1* ui);

        uint32_t GetCommandCount() const;
        bool GetCommand(uint32_t index, DSMPluginCommandInfoV1& command) const;
        bool InvokeCommand(uint32_t index);

        bool HasCapability(const char* capabilityId, char* provider, uint32_t providerCapacity) const;

    private:
        void* m_Impl = nullptr;
    };
}
