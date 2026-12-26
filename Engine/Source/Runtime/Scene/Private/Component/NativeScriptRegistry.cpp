#include "Component/NativeScriptRegistry.h"
#include "Component/NativeScript.h"

#include <mutex>
#include <string>
#include <unordered_map>

namespace DSM
{
    namespace
    {
        std::mutex g_NativeScriptRegistryMutex{};
        std::unordered_map<std::string, NativeScriptFactory> g_NativeScriptFactories{};
    }

    bool RegisterNativeScript(
        std::string_view scriptType,
        NativeScriptFactory factory)
    {
        if (scriptType.empty() || factory == nullptr) {
            return false;
        }
        std::lock_guard lock(g_NativeScriptRegistryMutex);
        return g_NativeScriptFactories
            .emplace(std::string{scriptType}, factory)
            .second;
    }

    bool UnregisterNativeScript(std::string_view scriptType)
    {
        if (scriptType.empty()) {
            return false;
        }
        std::lock_guard lock(g_NativeScriptRegistryMutex);
        return g_NativeScriptFactories.erase(std::string{scriptType}) > 0;
    }

    bool IsNativeScriptRegistered(std::string_view scriptType)
    {
        if (scriptType.empty()) {
            return false;
        }
        std::lock_guard lock(g_NativeScriptRegistryMutex);
        return g_NativeScriptFactories.contains(std::string{scriptType});
    }

    NativeScriptFactory FindNativeScriptFactory(std::string_view scriptType)
    {
        if (scriptType.empty()) {
            return nullptr;
        }
        std::lock_guard lock(g_NativeScriptRegistryMutex);
        const auto found = g_NativeScriptFactories.find(std::string{scriptType});
        return found != g_NativeScriptFactories.end()
            ? found->second
            : nullptr;
    }
}
