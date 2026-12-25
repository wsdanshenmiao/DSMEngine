#include "DSMPluginManager.h"

#include <nlohmann/json.hpp>

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

namespace
{
    constexpr std::string_view kEngineBuildId = "development";

    std::string ToLower(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return value;
    }

    bool ReadJson(const std::filesystem::path& path, nlohmann::json& result, std::string& error)
    {
        std::ifstream stream{path};
        if (!stream)
        {
            error = "无法打开插件 manifest: " + path.string();
            return false;
        }
        try
        {
            stream >> result;
            return result.is_object();
        }
        catch (const std::exception& exception)
        {
            error = "插件 manifest JSON 解析失败 " + path.string() + ": " + exception.what();
            return false;
        }
    }

    bool ReadStringArray(
        const nlohmann::json& object,
        const char* key,
        std::vector<std::string>& values,
        std::string& error,
        bool required)
    {
        if (!object.contains(key))
        {
            if (required)
            {
                error = std::string{"manifest 缺少 "} + key;
                return false;
            }
            return true;
        }
        if (!object[key].is_array())
        {
            error = std::string{key} + " 必须是数组";
            return false;
        }
        std::unordered_set<std::string> unique{};
        for (const auto& value : object[key])
        {
            if (!value.is_string())
            {
                error = std::string{key} + " 的元素必须是字符串";
                return false;
            }
            std::string text = value.get<std::string>();
            if (text.empty() || !unique.emplace(text).second)
            {
                error = std::string{key} + " 存在空值或重复值";
                return false;
            }
            values.push_back(std::move(text));
        }
        return true;
    }

    std::string Hex(const unsigned char* bytes, size_t count)
    {
        static constexpr char digits[] = "0123456789abcdef";
        std::string result{};
        result.resize(count * 2);
        for (size_t index = 0; index < count; ++index)
        {
            result[index * 2] = digits[(bytes[index] >> 4u) & 0x0fu];
            result[index * 2 + 1] = digits[bytes[index] & 0x0fu];
        }
        return result;
    }

    bool VerifyFileSha256(const std::filesystem::path& path, std::string& digest, std::string& error)
    {
        BCRYPT_ALG_HANDLE algorithm = nullptr;
        BCRYPT_HASH_HANDLE hash = nullptr;
        DWORD hashLength = 0;
        DWORD objectLength = 0;
        DWORD resultLength = 0;
        std::vector<UCHAR> objectBuffer{};
        std::vector<UCHAR> hashBytes{};
        bool ok = false;

        auto cleanup = [&]() {
            if (hash != nullptr) BCryptDestroyHash(hash);
            if (algorithm != nullptr) BCryptCloseAlgorithmProvider(algorithm, 0);
        };

        if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
            BCryptGetProperty(
                algorithm,
                BCRYPT_OBJECT_LENGTH,
                reinterpret_cast<PUCHAR>(&objectLength),
                sizeof(objectLength),
                &resultLength,
                0) < 0 ||
            BCryptGetProperty(
                algorithm,
                BCRYPT_HASH_LENGTH,
                reinterpret_cast<PUCHAR>(&hashLength),
                sizeof(hashLength),
                &resultLength,
                0) < 0)
        {
            error = "无法初始化 SHA-256";
            cleanup();
            return false;
        }

        objectBuffer.resize(objectLength);
        hashBytes.resize(hashLength);
        if (BCryptCreateHash(
                algorithm,
                &hash,
                objectBuffer.data(),
                objectLength,
                nullptr,
                0,
                0) < 0)
        {
            error = "无法创建 SHA-256 哈希对象";
            cleanup();
            return false;
        }

        std::ifstream stream{path, std::ios::binary};
        if (!stream)
        {
            error = "无法读取插件产物: " + path.string();
            cleanup();
            return false;
        }
        std::vector<char> buffer(64 * 1024);
        while (stream)
        {
            stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const std::streamsize count = stream.gcount();
            if (count > 0 &&
                BCryptHashData(
                    hash,
                    reinterpret_cast<PUCHAR>(buffer.data()),
                    static_cast<ULONG>(count),
                    0) < 0)
            {
                error = "计算插件哈希失败";
                cleanup();
                return false;
            }
        }
        if (BCryptFinishHash(hash, hashBytes.data(), hashLength, 0) < 0)
        {
            error = "完成插件哈希失败";
            cleanup();
            return false;
        }
        cleanup();
        digest = Hex(hashBytes.data(), hashBytes.size());
        (void)ok;
        return true;
    }

    bool ResolveRelativeFile(
        const std::filesystem::path& root,
        const std::string& relativeText,
        std::filesystem::path& result,
        std::string& error)
    {
        const std::filesystem::path relative{relativeText};
        if (relative.empty() || relative.is_absolute() ||
            relative.has_root_name() || relative.has_root_directory())
        {
            error = "插件产物路径必须是相对路径";
            return false;
        }
        for (const auto& part : relative)
        {
            if (part == "." || part == "..")
            {
                error = "插件产物路径不得包含 . 或 ..";
                return false;
            }
        }
        std::error_code ec;
        const auto canonicalRoot = std::filesystem::weakly_canonical(root, ec);
        if (ec)
        {
            error = "无法规范化插件根目录: " + root.string();
            return false;
        }
        const auto candidate = std::filesystem::weakly_canonical(canonicalRoot / relative, ec);
        if (ec || !std::filesystem::is_regular_file(candidate))
        {
            error = "插件模块不存在: " + (canonicalRoot / relative).string();
            return false;
        }
        const auto inside = candidate.lexically_relative(canonicalRoot);
        if (inside.empty() || inside.native().starts_with(L"..") || inside.is_absolute())
        {
            error = "插件模块路径越出插件目录";
            return false;
        }
        result = candidate;
        return true;
    }

    enum class TokenKind
    {
        Panel,
        Command,
        Capability
    };

    struct TokenRecord
    {
        uint64_t value = 0;
        TokenKind kind = TokenKind::Panel;
        std::string id;
        std::string title;
        std::string pluginId;
        DSMPluginPanelDrawFn draw = nullptr;
        DSMPluginCommandFn execute = nullptr;
        void* userData = nullptr;
        bool active = true;
    };

    struct PluginManifest
    {
        std::string id;
        std::string displayName;
        std::string version;
        std::string entry;
        std::string module;
        std::string sha256;
        uint32_t hostsMask = 0;
        DSMPluginLoadPhase loadPhase = DSM_PLUGIN_PHASE_EDITOR;
        std::vector<std::string> dependencies;
        std::vector<std::string> provides;
        std::vector<std::string> capabilities;
        std::filesystem::path manifestPath;
        std::filesystem::path modulePath;
    };

    struct Impl;

    struct PluginRecord
    {
        Impl* owner = nullptr;
        PluginManifest manifest{};
        HMODULE handle = nullptr;
        const DSMPluginApiV2* api = nullptr;
        void* state = nullptr;
        bool registered = false;
        bool started = false;
        std::vector<uint64_t> tokenOrder{};
    };

    struct Impl
    {
        std::vector<std::unique_ptr<PluginRecord>> plugins{};
        std::unordered_map<uint64_t, std::unique_ptr<TokenRecord>> tokens{};
        uint64_t nextToken = 1;
        uint32_t hostMask = 0;
        bool loaded = false;
        std::string lastError{};

        void SetError(std::string message)
        {
            lastError = std::move(message);
        }

        PluginRecord* FindPluginForToken(uint64_t value) const
        {
            for (const auto& plugin : plugins)
            {
                if (std::find(plugin->tokenOrder.begin(), plugin->tokenOrder.end(), value) !=
                    plugin->tokenOrder.end())
                {
                    return plugin.get();
                }
            }
            return nullptr;
        }

        void ForceCleanup(PluginRecord& plugin)
        {
            for (const uint64_t value : plugin.tokenOrder)
            {
                const auto it = tokens.find(value);
                if (it != tokens.end())
                {
                    it->second->active = false;
                    it->second->draw = nullptr;
                    it->second->execute = nullptr;
                    it->second->userData = nullptr;
                    tokens.erase(it);
                }
            }
            plugin.tokenOrder.clear();
        }

        void FreeAll()
        {
            for (auto it = plugins.rbegin(); it != plugins.rend(); ++it)
            {
                if ((*it)->handle != nullptr)
                {
                    FreeLibrary((*it)->handle);
                    (*it)->handle = nullptr;
                }
            }
            plugins.clear();
            tokens.clear();
            loaded = false;
        }
    };

    bool HasActiveId(const Impl& impl, TokenKind kind, std::string_view id)
    {
        for (const auto& [value, token] : impl.tokens)
        {
            (void)value;
            if (token->active && token->kind == kind && token->id == id)
            {
                return true;
            }
        }
        return false;
    }

    int32_t RegisterToken(
        PluginRecord* plugin,
        TokenKind kind,
        const char* id,
        const char* title,
        DSMPluginPanelDrawFn draw,
        DSMPluginCommandFn execute,
        void* userData,
        DSMPluginTokenV2* outToken)
    {
        if (plugin == nullptr || plugin->owner == nullptr ||
            id == nullptr || id[0] == '\0' || outToken == nullptr)
        {
            return 1;
        }
        if (kind != TokenKind::Capability && title == nullptr)
        {
            return 2;
        }
        if (kind == TokenKind::Panel && draw == nullptr)
        {
            return 3;
        }
        if (kind == TokenKind::Command && execute == nullptr)
        {
            return 4;
        }
        Impl& impl = *plugin->owner;
        if (HasActiveId(impl, kind, id))
        {
            return 5;
        }
        const uint64_t value = impl.nextToken++;
        auto record = std::make_unique<TokenRecord>();
        record->value = value;
        record->kind = kind;
        record->id = id;
        record->title = title != nullptr ? title : "";
        record->pluginId = plugin->manifest.id;
        record->draw = draw;
        record->execute = execute;
        record->userData = userData;
        impl.tokens.emplace(value, std::move(record));
        plugin->tokenOrder.push_back(value);
        outToken->value = value;
        return 0;
    }

    int32_t UnregisterToken(PluginRecord* plugin, TokenKind kind, DSMPluginTokenV2 token)
    {
        if (plugin == nullptr || plugin->owner == nullptr || token.value == 0)
        {
            return 1;
        }
        Impl& impl = *plugin->owner;
        const auto it = impl.tokens.find(token.value);
        if (it == impl.tokens.end() || it->second->kind != kind || !it->second->active)
        {
            return 2;
        }
        const auto owned = std::find(
            plugin->tokenOrder.begin(),
            plugin->tokenOrder.end(),
            token.value);
        if (owned == plugin->tokenOrder.end())
        {
            return 3;
        }
        plugin->tokenOrder.erase(owned);
        impl.tokens.erase(it);
        return 0;
    }

    int32_t RegisterPanel(
        void* context,
        const char* id,
        const char* title,
        DSMPluginPanelDrawFn draw,
        void* userData,
        DSMPluginTokenV2* outToken)
    {
        return RegisterToken(
            static_cast<PluginRecord*>(context),
            TokenKind::Panel, id, title, draw, nullptr, userData, outToken);
    }

    int32_t UnregisterPanel(void* context, DSMPluginTokenV2 token)
    {
        return UnregisterToken(static_cast<PluginRecord*>(context), TokenKind::Panel, token);
    }

    int32_t RegisterCommand(
        void* context,
        const char* id,
        const char* title,
        DSMPluginCommandFn execute,
        void* userData,
        DSMPluginTokenV2* outToken)
    {
        return RegisterToken(
            static_cast<PluginRecord*>(context),
            TokenKind::Command, id, title, nullptr, execute, userData, outToken);
    }

    int32_t UnregisterCommand(void* context, DSMPluginTokenV2 token)
    {
        return UnregisterToken(static_cast<PluginRecord*>(context), TokenKind::Command, token);
    }

    int32_t RegisterCapability(void* context, const char* id, DSMPluginTokenV2* outToken)
    {
        return RegisterToken(
            static_cast<PluginRecord*>(context),
            TokenKind::Capability, id, "", nullptr, nullptr, nullptr, outToken);
    }

    int32_t UnregisterCapability(void* context, DSMPluginTokenV2 token)
    {
        return UnregisterToken(static_cast<PluginRecord*>(context), TokenKind::Capability, token);
    }

    void PluginLog(void*, uint32_t level, const char* message)
    {
        if (message != nullptr)
        {
            std::fprintf(stderr, "[plugin:%u] %s\n", level, message);
        }
    }

    template <typename Service>
    int32_t FillService(
        const Service& service,
        uint32_t minimumVersion,
        uint32_t outServiceSize,
        void* outService)
    {
        if (outService == nullptr || outServiceSize < sizeof(Service))
        {
            return DSM_PLUGIN_ERROR_INVALID_ARGUMENT;
        }
        const uint32_t requestedMajor = minimumVersion >> 16u;
        const uint32_t requestedMinor = minimumVersion & 0xffffu;
        if (requestedMajor != service.abiMajor || requestedMinor > service.abiMinor)
        {
            return DSM_PLUGIN_ERROR_VERSION_UNSUPPORTED;
        }
        std::memcpy(outService, &service, sizeof(Service));
        return DSM_PLUGIN_OK;
    }

    int32_t QueryService(
        void* hostContext,
        const char* serviceId,
        uint32_t minimumVersion,
        void* outService,
        uint32_t outServiceSize)
    {
        if (hostContext == nullptr || serviceId == nullptr || outService == nullptr)
        {
            return DSM_PLUGIN_ERROR_INVALID_ARGUMENT;
        }
        auto* plugin = static_cast<PluginRecord*>(hostContext);
        if (plugin->owner == nullptr)
        {
            return DSM_PLUGIN_ERROR_INVALID_ARGUMENT;
        }
        Impl& impl = *plugin->owner;

        if (std::strcmp(serviceId, DSM_PLUGIN_SERVICE_LOG_V1) == 0)
        {
            const DSMPluginLogServiceV1 service{
                sizeof(DSMPluginLogServiceV1),
                1u,
                0u,
                plugin,
                &PluginLog
            };
            return FillService(service, minimumVersion, outServiceSize, outService);
        }

        const bool isEditorService =
            std::strcmp(serviceId, DSM_PLUGIN_SERVICE_EDITOR_UI_V1) == 0 ||
            std::strcmp(serviceId, DSM_PLUGIN_SERVICE_EDITOR_COMMANDS_V1) == 0 ||
            std::strcmp(serviceId, DSM_PLUGIN_SERVICE_EDITOR_CAPABILITIES_V1) == 0;
        if (isEditorService && (impl.hostMask & DSM_PLUGIN_HOST_EDITOR) == 0)
        {
            return DSM_PLUGIN_ERROR_HOST_UNAVAILABLE;
        }

        if (std::strcmp(serviceId, DSM_PLUGIN_SERVICE_EDITOR_UI_V1) == 0)
        {
            const DSMEditorUiServiceV1 service{
                sizeof(DSMEditorUiServiceV1),
                1u,
                0u,
                plugin,
                nullptr,
                nullptr,
                &RegisterPanel,
                &UnregisterPanel
            };
            return FillService(service, minimumVersion, outServiceSize, outService);
        }
        if (std::strcmp(serviceId, DSM_PLUGIN_SERVICE_EDITOR_COMMANDS_V1) == 0)
        {
            const DSMPluginEditorCommandsServiceV1 service{
                sizeof(DSMPluginEditorCommandsServiceV1),
                1u,
                0u,
                plugin,
                &RegisterCommand,
                &UnregisterCommand
            };
            return FillService(service, minimumVersion, outServiceSize, outService);
        }
        if (std::strcmp(serviceId, DSM_PLUGIN_SERVICE_EDITOR_CAPABILITIES_V1) == 0)
        {
            const DSMPluginEditorCapabilitiesServiceV1 service{
                sizeof(DSMPluginEditorCapabilitiesServiceV1),
                1u,
                0u,
                plugin,
                &RegisterCapability,
                &UnregisterCapability
            };
            return FillService(service, minimumVersion, outServiceSize, outService);
        }
        return DSM_PLUGIN_ERROR_NOT_FOUND;
    }

    DSMPluginContextV2 MakeContext(Impl& impl, PluginRecord& plugin)
    {
        DSMPluginContextV2 context{};
        context.structSize = sizeof(DSMPluginContextV2);
        context.abiMajor = DSM_PLUGIN_ABI_MAJOR;
        context.abiMinor = DSM_PLUGIN_ABI_MINOR;
        context.hostContext = &plugin;
        context.queryService = &QueryService;
        return context;
    }

    bool ParseManifest(
        const std::filesystem::path& manifestPath,
        PluginManifest& manifest,
        std::string& error)
    {
        nlohmann::json root{};
        if (!ReadJson(manifestPath, root, error))
        {
            return false;
        }
        if (root.value("schemaVersion", 0) != 1)
        {
            error = "插件 manifest schemaVersion 必须为 1: " + manifestPath.string();
            return false;
        }
        auto requireString = [&](const char* key, std::string& out) -> bool {
            if (!root.contains(key) || !root[key].is_string() ||
                root[key].get<std::string>().empty())
            {
                error = std::string{"插件 manifest 缺少非空字符串字段 "} + key;
                return false;
            }
            out = root[key].get<std::string>();
            return true;
        };

        PluginManifest parsed{};
        parsed.manifestPath = manifestPath;
        if (!requireString("id", parsed.id) ||
            !requireString("displayName", parsed.displayName) ||
            !requireString("version", parsed.version) ||
            !requireString("entry", parsed.entry) ||
            !requireString("module", parsed.module) ||
            !requireString("sha256", parsed.sha256))
        {
            return false;
        }

        if (!root.contains("target") || !root["target"].is_object() ||
            root["target"].value("os", std::string{}) != "windows" ||
            root["target"].value("architecture", std::string{}) != "x64")
        {
            error = "插件部署 manifest 的目标平台或架构无效: " + manifestPath.string();
            return false;
        }
        if (root.value("engineApi", 0u) != 1u ||
            root.value("editorApi", 1u) != 1u ||
            root.value("pluginAbi", 0u) != DSM_PLUGIN_ABI_MAJOR ||
            root.value("engineBuildId", std::string{}) != kEngineBuildId)
        {
            error = "插件 Engine/Editor API、ABI 或构建 ID 不匹配: " + manifestPath.string();
            return false;
        }

        if (!root.contains("hosts") || !root["hosts"].is_array() || root["hosts"].empty())
        {
            error = "插件 manifest hosts 必须是非空数组";
            return false;
        }
        std::unordered_set<std::string> hostNames{};
        for (const auto& hostValue : root["hosts"])
        {
            if (!hostValue.is_string())
            {
                error = "插件 hosts 元素必须是字符串";
                return false;
            }
            const std::string host = hostValue.get<std::string>();
            if (!hostNames.emplace(host).second)
            {
                error = "插件 hosts 包含重复值";
                return false;
            }
            if (host == "runtime")
            {
                parsed.hostsMask |= DSM_PLUGIN_HOST_RUNTIME;
            }
            else if (host == "editor")
            {
                parsed.hostsMask |= DSM_PLUGIN_HOST_EDITOR;
            }
            else
            {
                error = "插件 hosts 含未知值: " + host;
                return false;
            }
        }

        const std::string phase = root.value("loadPhase", std::string{});
        if (phase == "engine")
        {
            parsed.loadPhase = DSM_PLUGIN_PHASE_ENGINE;
        }
        else if (phase == "project")
        {
            parsed.loadPhase = DSM_PLUGIN_PHASE_PROJECT;
        }
        else if (phase == "editor")
        {
            parsed.loadPhase = DSM_PLUGIN_PHASE_EDITOR;
        }
        else
        {
            error = "插件 loadPhase 无效: " + manifestPath.string();
            return false;
        }

        if (!ReadStringArray(root, "requires", parsed.dependencies, error, false) ||
            !ReadStringArray(root, "provides", parsed.provides, error, false) ||
            !ReadStringArray(root, "capabilities", parsed.capabilities, error, false))
        {
            return false;
        }

        const auto manifestRoot = std::filesystem::absolute(manifestPath).lexically_normal().parent_path();
        std::string actualSha256{};
        if (!ResolveRelativeFile(manifestRoot, parsed.module, parsed.modulePath, error) ||
            !VerifyFileSha256(parsed.modulePath, actualSha256, error))
        {
            return false;
        }
        if (ToLower(actualSha256) != ToLower(parsed.sha256))
        {
            error = "插件产物 SHA-256 与 manifest 不匹配: " + manifestPath.string();
            return false;
        }
        manifest = std::move(parsed);
        return true;
    }

    bool ValidatePhaseForHost(const PluginManifest& manifest, uint32_t hostMask, std::string& error)
    {
        const uint32_t bothHosts = DSM_PLUGIN_HOST_RUNTIME | DSM_PLUGIN_HOST_EDITOR;
        if ((manifest.hostsMask & bothHosts) == bothHosts &&
            manifest.loadPhase == DSM_PLUGIN_PHASE_EDITOR)
        {
            error = "双 Host 插件不允许 editor 阶段: " + manifest.id;
            return false;
        }
        if ((hostMask & DSM_PLUGIN_HOST_RUNTIME) != 0 &&
            manifest.loadPhase == DSM_PLUGIN_PHASE_EDITOR)
        {
            error = "Runtime Host 不允许加载 editor 阶段插件: " + manifest.id;
            return false;
        }
        if ((hostMask & DSM_PLUGIN_HOST_EDITOR) != 0 &&
            (hostMask & DSM_PLUGIN_HOST_RUNTIME) == 0 &&
            manifest.loadPhase == DSM_PLUGIN_PHASE_ENGINE)
        {
            error = "EditorHost 不允许加载 engine 阶段插件: " + manifest.id;
            return false;
        }
        return true;
    }

    bool SortPlugins(
        const std::vector<PluginManifest>& manifests,
        std::vector<const PluginManifest*>& ordered,
        std::string& error)
    {
        std::unordered_map<std::string, const PluginManifest*> byId{};
        std::unordered_map<std::string, std::string> claims{};
        for (const auto& manifest : manifests)
        {
            if (!byId.emplace(manifest.id, &manifest).second)
            {
                error = "插件 ID 重复: " + manifest.id;
                return false;
            }
            for (const auto& claim : manifest.provides)
            {
                if (!claims.emplace(claim, manifest.id).second)
                {
                    error = "插件能力声明冲突: " + claim;
                    return false;
                }
            }
            for (const auto& capability : manifest.capabilities)
            {
                if (!claims.emplace(capability, manifest.id).second)
                {
                    error = "插件能力声明冲突: " + capability;
                    return false;
                }
            }
        }

        for (const auto& manifest : manifests)
        {
            for (const auto& dependency : manifest.dependencies)
            {
                const auto it = byId.find(dependency);
                if (it == byId.end())
                {
                    error = "插件 " + manifest.id + " 缺少依赖: " + dependency;
                    return false;
                }
                if (it->second->loadPhase > manifest.loadPhase)
                {
                    error = "插件跨阶段依赖顺序非法: " + manifest.id + " -> " + dependency;
                    return false;
                }
            }
        }

        std::unordered_map<std::string, int> state{};
        std::vector<std::string> stack{};
        std::function<bool(const PluginManifest&)> visit =
            [&](const PluginManifest& manifest) -> bool {
            const int current = state[manifest.id];
            if (current == 1)
            {
                error = "插件依赖存在循环: " + manifest.id;
                return false;
            }
            if (current == 2)
            {
                return true;
            }
            state[manifest.id] = 1;
            stack.push_back(manifest.id);
            std::vector<std::string> dependencies = manifest.dependencies;
            std::sort(dependencies.begin(), dependencies.end());
            for (const auto& dependency : dependencies)
            {
                const auto* target = byId.at(dependency);
                if (target->loadPhase == manifest.loadPhase && !visit(*target))
                {
                    return false;
                }
            }
            stack.pop_back();
            state[manifest.id] = 2;
            ordered.push_back(&manifest);
            return true;
        };

        for (const int phase : {0, 1, 2})
        {
            std::vector<const PluginManifest*> phasePlugins{};
            for (const auto& manifest : manifests)
            {
                if (static_cast<int>(manifest.loadPhase) == phase)
                {
                    phasePlugins.push_back(&manifest);
                }
            }
            std::sort(phasePlugins.begin(), phasePlugins.end(), [](const auto* left, const auto* right) {
                return left->id < right->id;
            });
            for (const auto* manifest : phasePlugins)
            {
                if (!visit(*manifest))
                {
                    return false;
                }
            }
        }
        return true;
    }

    void Rollback(Impl& impl)
    {
        for (auto it = impl.plugins.rbegin(); it != impl.plugins.rend(); ++it)
        {
            if ((*it)->api != nullptr &&
                ((*it)->registered || (*it)->state != nullptr) &&
                (*it)->api->shutdown != nullptr)
            {
                (void)(*it)->api->shutdown((*it)->state);
            }
            impl.ForceCleanup(**it);
        }
        impl.FreeAll();
    }
}

namespace DSM
{
    DSMPluginManager::DSMPluginManager()
        : m_Impl(new Impl())
    {
    }

    DSMPluginManager::~DSMPluginManager()
    {
        (void)Unload();
        delete static_cast<Impl*>(m_Impl);
        m_Impl = nullptr;
    }

    bool DSMPluginManager::LoadRoots(
        const wchar_t* const* roots,
        uint32_t rootCount,
        uint32_t hostMask,
        const wchar_t* onlyPluginId)
    {
        Impl& impl = *static_cast<Impl*>(m_Impl);
        impl.lastError.clear();
        if (impl.loaded)
        {
            impl.SetError("插件管理器已处于加载状态");
            return false;
        }
        if (roots == nullptr || rootCount == 0 ||
            (hostMask & (DSM_PLUGIN_HOST_RUNTIME | DSM_PLUGIN_HOST_EDITOR)) == 0)
        {
            impl.SetError("插件加载根目录或 Host 角色无效");
            return false;
        }

        std::vector<PluginManifest> discovered{};
        std::unordered_set<std::string> seenIds{};
        for (uint32_t rootIndex = 0; rootIndex < rootCount; ++rootIndex)
        {
            const std::filesystem::path root{roots[rootIndex]};
            std::error_code ec;
            if (!std::filesystem::is_directory(root, ec))
            {
                continue;
            }
            for (std::filesystem::recursive_directory_iterator it(
                     root,
                     std::filesystem::directory_options::skip_permission_denied,
                     ec),
                 end;
                 !ec && it != end;
                 it.increment(ec))
            {
                if (!it->is_regular_file(ec) ||
                    it->path().extension() != ".json" ||
                    !it->path().filename().string().ends_with(".dsmplugin.json"))
                {
                    continue;
                }
                PluginManifest manifest{};
                std::string error{};
                if (!ParseManifest(it->path(), manifest, error))
                {
                    impl.SetError(error);
                    return false;
                }
                if (!seenIds.emplace(manifest.id).second)
                {
                    impl.SetError("发现重复插件 ID: " + manifest.id);
                    return false;
                }
                discovered.push_back(std::move(manifest));
            }
        }

        std::vector<PluginManifest> selected{};
        const std::wstring onlyId = onlyPluginId != nullptr ? onlyPluginId : L"";
        bool onlyFound = onlyPluginId == nullptr;
        for (auto& manifest : discovered)
        {
            if (!onlyId.empty())
            {
                const std::wstring candidate(manifest.id.begin(), manifest.id.end());
                const std::wstring moduleStem = manifest.modulePath.stem().wstring();
                if (candidate != onlyId && moduleStem != onlyId)
                {
                    continue;
                }
                onlyFound = true;
            }
            if ((manifest.hostsMask & hostMask) == 0)
            {
                continue;
            }
            std::string error{};
            if (!ValidatePhaseForHost(manifest, hostMask, error))
            {
                impl.SetError(error);
                return false;
            }
            selected.push_back(std::move(manifest));
        }
        if (!onlyFound)
        {
            impl.SetError("未找到指定插件 ID");
            return false;
        }
        if (selected.empty())
        {
            impl.loaded = true;
            impl.hostMask = hostMask;
            return true;
        }

        std::vector<const PluginManifest*> ordered{};
        std::string error{};
        if (!SortPlugins(selected, ordered, error))
        {
            impl.SetError(error);
            return false;
        }

        impl.hostMask = hostMask;
        impl.plugins.reserve(ordered.size());
        for (const auto* manifest : ordered)
        {
            auto record = std::make_unique<PluginRecord>();
            record->owner = &impl;
            record->manifest = *manifest;
            record->handle = LoadLibraryW(manifest->modulePath.wstring().c_str());
            if (record->handle == nullptr)
            {
                impl.SetError("加载插件 DLL 失败: " + manifest->modulePath.string());
                Rollback(impl);
                return false;
            }
            using GetApiFn = const DSMPluginApiV2* (*)(uint32_t);
            const auto getApi = reinterpret_cast<GetApiFn>(
                GetProcAddress(record->handle, manifest->entry.c_str()));
            const uint32_t hostAbi =
                (DSM_PLUGIN_ABI_MAJOR << 16u) | DSM_PLUGIN_ABI_MINOR;
            record->api = getApi != nullptr ? getApi(hostAbi) : nullptr;
            if (record->api == nullptr ||
                record->api->structSize < sizeof(DSMPluginApiV2) ||
                record->api->abiMajor != DSM_PLUGIN_ABI_MAJOR ||
                record->api->id == nullptr ||
                manifest->id != record->api->id ||
                record->api->version == nullptr ||
                manifest->version != record->api->version ||
                record->api->hostsMask != manifest->hostsMask ||
                record->api->loadPhase != manifest->loadPhase ||
                record->api->registerPlugin == nullptr ||
                record->api->startup == nullptr ||
                record->api->shutdown == nullptr)
            {
                impl.SetError("插件二进制描述与部署 manifest 不匹配: " + manifest->id);
                impl.plugins.push_back(std::move(record));
                Rollback(impl);
                return false;
            }
            impl.plugins.push_back(std::move(record));
        }

        for (auto& plugin : impl.plugins)
        {
            const DSMPluginContextV2 context = MakeContext(impl, *plugin);
            void* state = nullptr;
            plugin->registered = true;
            const int32_t result = plugin->api->registerPlugin(&context, &state);
            plugin->state = state;
            if (result != 0)
            {
                impl.SetError("插件 Register 失败: " + plugin->manifest.id);
                Rollback(impl);
                return false;
            }
        }
        for (auto& plugin : impl.plugins)
        {
            const int32_t result = plugin->api->startup(plugin->state);
            if (result != 0)
            {
                impl.SetError("插件 Startup 失败: " + plugin->manifest.id);
                Rollback(impl);
                return false;
            }
            plugin->started = true;
        }

        impl.loaded = true;
        return true;
    }

    bool DSMPluginManager::Unload()
    {
        Impl& impl = *static_cast<Impl*>(m_Impl);
        if (!impl.loaded && impl.plugins.empty())
        {
            return true;
        }
        bool shutdownFailed = false;
        for (auto it = impl.plugins.rbegin(); it != impl.plugins.rend(); ++it)
        {
            if ((*it)->registered && (*it)->api != nullptr &&
                (*it)->api->shutdown != nullptr)
            {
                if ((*it)->api->shutdown((*it)->state) != 0)
                {
                    shutdownFailed = true;
                    impl.SetError("插件关闭失败，拒绝卸载: " + (*it)->manifest.id);
                }
                (*it)->registered = false;
                (*it)->started = false;
            }
        }
        for (const auto& plugin : impl.plugins)
        {
            if (!plugin->tokenOrder.empty())
            {
                impl.SetError("插件存在未归还注册令牌，拒绝卸载: " + plugin->manifest.id);
                return false;
            }
        }
        if (shutdownFailed)
        {
            return false;
        }
        impl.FreeAll();
        return true;
    }

    const char* DSMPluginManager::LastError() const
    {
        return static_cast<const Impl*>(m_Impl)->lastError.c_str();
    }

    uint32_t DSMPluginManager::GetPluginCount() const
    {
        return static_cast<uint32_t>(static_cast<const Impl*>(m_Impl)->plugins.size());
    }

    const char* DSMPluginManager::GetPluginId(uint32_t index) const
    {
        const Impl& impl = *static_cast<const Impl*>(m_Impl);
        return index < impl.plugins.size() ? impl.plugins[index]->manifest.id.c_str() : nullptr;
    }

    uint32_t DSMPluginManager::GetPanelCount() const
    {
        const Impl& impl = *static_cast<const Impl*>(m_Impl);
        uint32_t count = 0;
        for (const auto& plugin : impl.plugins)
        {
            for (const uint64_t value : plugin->tokenOrder)
            {
                const auto it = impl.tokens.find(value);
                if (it != impl.tokens.end() && it->second->kind == TokenKind::Panel)
                {
                    ++count;
                }
            }
        }
        return count;
    }

    bool DSMPluginManager::GetPanel(uint32_t index, DSMPluginPanelInfoV2& panel) const
    {
        const Impl& impl = *static_cast<const Impl*>(m_Impl);
        uint32_t current = 0;
        for (const auto& plugin : impl.plugins)
        {
            for (const uint64_t value : plugin->tokenOrder)
            {
                const auto it = impl.tokens.find(value);
                if (it == impl.tokens.end() || it->second->kind != TokenKind::Panel)
                {
                    continue;
                }
                if (current++ == index)
                {
                    panel.structSize = sizeof(panel);
                    panel.title = it->second->title.c_str();
                    panel.draw = it->second->draw;
                    panel.userData = it->second->userData;
                    return true;
                }
            }
        }
        return false;
    }

    bool DSMPluginManager::InvokePanel(uint32_t index, const DSMEditorUiContextV2* ui)
    {
        DSMPluginPanelInfoV2 panel{};
        if (!GetPanel(index, panel) || panel.draw == nullptr)
        {
            return false;
        }
        DSMEditorUiServiceV1 drawService{};
        drawService.structSize = sizeof(drawService);
        drawService.abiMajor = 1u;
        drawService.abiMinor = 0u;
        if (ui != nullptr)
        {
            drawService.serviceContext = ui->hostContext;
            drawService.text = ui->text;
            drawService.button = ui->button;
        }
        panel.draw(panel.userData, &drawService);
        return true;
    }

    uint32_t DSMPluginManager::GetCommandCount() const
    {
        const Impl& impl = *static_cast<const Impl*>(m_Impl);
        uint32_t count = 0;
        for (const auto& plugin : impl.plugins)
        {
            for (const uint64_t value : plugin->tokenOrder)
            {
                const auto it = impl.tokens.find(value);
                if (it != impl.tokens.end() && it->second->kind == TokenKind::Command)
                {
                    ++count;
                }
            }
        }
        return count;
    }

    bool DSMPluginManager::GetCommand(uint32_t index, DSMPluginCommandInfoV2& command) const
    {
        const Impl& impl = *static_cast<const Impl*>(m_Impl);
        uint32_t current = 0;
        for (const auto& plugin : impl.plugins)
        {
            for (const uint64_t value : plugin->tokenOrder)
            {
                const auto it = impl.tokens.find(value);
                if (it == impl.tokens.end() || it->second->kind != TokenKind::Command)
                {
                    continue;
                }
                if (current++ == index)
                {
                    command.structSize = sizeof(command);
                    command.title = it->second->title.c_str();
                    command.execute = it->second->execute;
                    command.userData = it->second->userData;
                    return true;
                }
            }
        }
        return false;
    }

    bool DSMPluginManager::InvokeCommand(uint32_t index)
    {
        DSMPluginCommandInfoV2 command{};
        if (!GetCommand(index, command) || command.execute == nullptr)
        {
            return false;
        }
        command.execute(command.userData);
        return true;
    }

    bool DSMPluginManager::HasCapability(
        const char* capabilityId,
        char* provider,
        uint32_t providerCapacity) const
    {
        if (capabilityId == nullptr)
        {
            return false;
        }
        const Impl& impl = *static_cast<const Impl*>(m_Impl);
        for (const auto& [value, token] : impl.tokens)
        {
            (void)value;
            if (token->kind == TokenKind::Capability &&
                token->id == capabilityId &&
                token->active)
            {
                if (provider != nullptr && providerCapacity > 0)
                {
                    std::snprintf(provider, providerCapacity, "%s", token->pluginId.c_str());
                }
                return true;
            }
        }
        return false;
    }
}
