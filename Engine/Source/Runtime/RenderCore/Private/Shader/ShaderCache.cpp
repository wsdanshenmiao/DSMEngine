#include "Shader/ShaderCache.h"

#include "ContentPaths.h"
#include "Device.h"
#include "EngineConfig.h"
#include "Macro.h"
#include "Shader/Detail/ShaderCacheKey.h"
#include "Shader/Detail/ShaderDependency.h"
#include "Shader/Detail/ShaderDiskCache.h"
#include "Shader/Detail/ShaderIncludeHandler.h"
#include "Shader/ShaderCompiler.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

namespace DSM {
    namespace {
        std::string ErrorMessage(const ShaderCompileError& error)
        {
            return std::format(
                "Shader 处理失败 [{}] {}:{}: {}",
                static_cast<int>(error.code),
                error.virtualPath,
                error.entryPoint,
                error.diagnostic);
        }

        uint64_t MebibytesToBytes(uint32_t value)
        {
            return static_cast<uint64_t>(value) *
                ShaderCacheDetail::kBytesPerMiB;
        }
    }

    class ShaderCache::Impl
    {
    public:
        explicit Impl(IDevice& device)
            : m_Device(&device),
              m_OwnerThread(std::this_thread::get_id()),
              m_Options(ShaderCompiler::GetDefaultOptions()),
              m_CompilerVersion(m_Compiler.GetVersion())
        {
            RefreshContextIfNeeded();
        }

        std::expected<ShaderHandle, ShaderCompileError> Get(
            const ShaderCompileDesc& desc)
        {
            AssertOwnerThread();
            auto acquired = AcquireEntry(desc);
            if (!acquired) {
                return std::unexpected(acquired.error());
            }

            CacheEntry& entry = *acquired->entry;
            if (entry.shader != nullptr) {
                return entry.shader;
            }

            const ShaderCompileDesc& compileDesc = entry.key.desc;
            ShaderHandle shader = m_Device->CreateShader(
                ShaderDesc{}
                    .SetShaderType(compileDesc.type)
                    .SetEntryName(compileDesc.enterPoint)
                    .SetDebugName(compileDesc.enterPoint),
                entry.byteCode.GetByteCode(),
                entry.byteCode.GetByteCodeSize());
            if (shader == nullptr) {
                ++m_Stats.failures;
                return std::unexpected(ShaderCompileError{
                    .code = ShaderErrorCode::CreateShaderFailed,
                    .virtualPath = compileDesc.fileName,
                    .entryPoint = compileDesc.enterPoint,
                    .diagnostic = "IDevice::CreateShader 返回空 handle"
                });
            }

            entry.shader = shader;
            ++m_Stats.shaderCreations;
            return entry.shader;
        }

        std::expected<ShaderByteCode, ShaderCompileError> GetByteCode(
            const ShaderCompileDesc& desc)
        {
            AssertOwnerThread();
            auto acquired = AcquireEntry(desc);
            if (!acquired) {
                return std::unexpected(acquired.error());
            }
            return acquired->entry->byteCode;
        }

        void InvalidateSources()
        {
            AssertOwnerThread();
            ++m_SourceRevision;
            ClearMemoryCache();
            if (m_HasContext) {
                m_Context.sourceRevision = m_SourceRevision;
            }
        }

        ShaderCacheStats GetStats() const noexcept
        {
            AssertOwnerThread();
            return m_Stats;
        }

        void ResetStats() noexcept
        {
            AssertOwnerThread();
            m_Stats = {};
        }

    private:
        struct CacheEntry
        {
            ShaderCacheDetail::ShaderCompileKey key{};
            ShaderByteCode byteCode;
            ShaderHandle shader{};

            CacheEntry(
                ShaderCacheDetail::ShaderCompileKey compileKey,
                ShaderByteCode&& value)
                : key(std::move(compileKey)),
                  byteCode(std::move(value)) {}
        };

        struct ShaderCacheContext
        {
            uint64_t projectGeneration = 0;
            uint64_t sourceRevision = 0;
            std::filesystem::path engineCacheRoot{};
            std::filesystem::path projectCacheRoot{};
            uint64_t engineBudgetBytes = 0;
            uint64_t projectBudgetBytes = 0;
            uint64_t maxEntryBytes = 0;
        };

        struct PreparedRequest
        {
            ShaderCompileDesc desc{};
            ShaderCacheDetail::ShaderRootRequestKey rootKey{};
            ShaderCacheDetail::StableHash128 rootRequestHash{};
            ShaderCacheDetail::ShaderDiskCacheTarget diskTarget{};
            ShaderCacheDetail::ShaderSourceSet sources{};
            std::optional<ShaderCacheDetail::ShaderCompileKey> compileKey{};
            std::optional<ContentPaths::ShaderOrigin> origin{};
        };

        struct Acquisition
        {
            CacheEntry* entry = nullptr;
            bool memoryHit = false;
        };

        struct MaintenanceState
        {
            std::chrono::steady_clock::time_point lastRun{};
            uint64_t storesSinceRun = 0;
            uint64_t estimatedBytes = 0;
            bool hasEstimate = false;
        };

        void AssertOwnerThread() const noexcept
        {
            DSM_CORE_ASSERT(
                m_OwnerThread == std::this_thread::get_id(),
                "ShaderCache 只允许在创建它的主线程调用");
        }

        void ClearMemoryCache()
        {
            m_Entries.clear();
            m_ResolvedRoots.clear();
        }

        ShaderCacheContext BuildContext(uint64_t projectGeneration) const
        {
            const ShaderCacheSettings settings =
                EngineConfig::GetShaderCacheSettings();
            ShaderCacheContext context{};
            context.projectGeneration = projectGeneration;
            context.sourceRevision = m_SourceRevision;
            const auto derivedRoot = ContentPaths::GetUserDerivedDataRoot();
            if (!derivedRoot.empty()) {
                context.engineCacheRoot = derivedRoot / "ShaderCache";
            }
            if (const auto& projectRoot = ContentPaths::GetProjectRoot();
                !projectRoot.empty()) {
                context.projectCacheRoot =
                    projectRoot / "Intermediate" / "ShaderCache";
            }
            context.engineBudgetBytes = std::max(
                MebibytesToBytes(settings.engineBudgetMiB),
                ShaderCacheDetail::kBytesPerMiB);
            context.projectBudgetBytes = std::max(
                MebibytesToBytes(settings.projectBudgetMiB),
                ShaderCacheDetail::kBytesPerMiB);
            context.maxEntryBytes = std::max(
                MebibytesToBytes(settings.maxEntryMiB),
                ShaderCacheDetail::kBytesPerMiB);
            return context;
        }

        void RefreshContextIfNeeded()
        {
            const uint64_t projectGeneration =
                ContentPaths::GetProjectGeneration();
            if (m_HasContext &&
                m_Context.projectGeneration == projectGeneration &&
                m_Context.sourceRevision == m_SourceRevision) {
                return;
            }
            ClearMemoryCache();
            if (!m_HasContext ||
                m_Context.projectGeneration != projectGeneration) {
                m_Maintenance = {};
            }
            m_Context = BuildContext(projectGeneration);
            m_HasContext = true;
        }

        ShaderCacheDetail::ShaderDiskCacheTarget ResolveDiskTarget(
            ContentPaths::ShaderOrigin origin) const
        {
            ShaderCacheDetail::ShaderDiskCacheTarget target{};
            if (origin == ContentPaths::ShaderOrigin::Engine) {
                target.cacheRoot = m_Context.engineCacheRoot;
                target.budgetBytes = m_Context.engineBudgetBytes;
            }
            else {
                target.cacheRoot = m_Context.projectCacheRoot;
                target.budgetBytes = m_Context.projectBudgetBytes;
            }
            target.maxEntryBytes = std::min(
                m_Context.maxEntryBytes, target.budgetBytes);
            return target;
        }

        static size_t OriginIndex(ContentPaths::ShaderOrigin origin) noexcept
        {
            return origin == ContentPaths::ShaderOrigin::Engine ? 0 : 1;
        }

        void MaybeRunMaintenance(
            const PreparedRequest& request,
            bool force = false)
        {
            if (!request.origin || !request.diskTarget.IsValid()) {
                return;
            }
            const size_t index = OriginIndex(*request.origin);
            MaintenanceState& state = m_Maintenance[index];
            const auto now = std::chrono::steady_clock::now();
            constexpr auto kPeriod = std::chrono::minutes(10);
            constexpr uint64_t kStoreThreshold = 64;
            if (!force &&
                state.lastRun.time_since_epoch().count() != 0 &&
                state.storesSinceRun < kStoreThreshold &&
                now - state.lastRun < kPeriod) {
                return;
            }
            state.estimatedBytes =
                m_DiskCache.Maintain(request.diskTarget);
            state.hasEstimate = true;
            state.lastRun = now;
            state.storesSinceRun = 0;
        }

        void NotifyDiskWrite(
            const PreparedRequest& request,
            uint64_t writtenBytes)
        {
            if (!request.origin || !request.diskTarget.IsValid()) {
                return;
            }
            MaintenanceState& state =
                m_Maintenance[OriginIndex(*request.origin)];
            state.estimatedBytes =
                state.estimatedBytes >
                    std::numeric_limits<uint64_t>::max() - writtenBytes
                ? std::numeric_limits<uint64_t>::max()
                : state.estimatedBytes + writtenBytes;
            state.hasEstimate = true;
            ++state.storesSinceRun;
            const uint64_t highWatermark =
                (request.diskTarget.budgetBytes / 100) * 90 +
                ((request.diskTarget.budgetBytes % 100) * 90) / 100;
            if (state.estimatedBytes > highWatermark) {
                MaybeRunMaintenance(request, true);
            }
            else {
                MaybeRunMaintenance(request);
            }
        }

        std::expected<PreparedRequest, ShaderCompileError>
        PrepareRequest(const ShaderCompileDesc& desc)
        {
            auto canonicalDesc =
                ShaderCacheDetail::CanonicalizeShaderCompileDesc(desc);
            if (!canonicalDesc) {
                return std::unexpected(canonicalDesc.error());
            }

            auto mainFile =
                ShaderCacheDetail::LoadShaderSourceFile(canonicalDesc->fileName);
            if (!mainFile) {
                return std::unexpected(ShaderCompileError{
                    .code = ShaderErrorCode::SourceNotFound,
                    .virtualPath = canonicalDesc->fileName,
                    .entryPoint = canonicalDesc->enterPoint,
                    .diagnostic = mainFile.error()
                });
            }
            const ShaderCacheDetail::StableHash128 mainHash =
                mainFile->contentHash;

            PreparedRequest request{};
            request.desc = *canonicalDesc;
            auto added = request.sources.AddFile(std::move(*mainFile));
            if (!added) {
                return std::unexpected(ShaderCompileError{
                    .code = ShaderErrorCode::SourceNotFound,
                    .virtualPath = canonicalDesc->fileName,
                    .entryPoint = canonicalDesc->enterPoint,
                    .diagnostic = added.error()
                });
            }
            request.rootKey =
                ShaderCacheDetail::BuildShaderRootRequestKey(
                    request.desc,
                    m_Options,
                    m_CompilerVersion,
                    mainHash);
            request.rootRequestHash =
                ShaderCacheDetail::ComputeShaderRootRequestKeyHash(
                    request.rootKey);
            request.origin =
                ShaderCacheDetail::GetShaderOrigin(request.desc.fileName);
            if (request.origin) {
                request.diskTarget = ResolveDiskTarget(*request.origin);
            }
            return request;
        }

        bool ValidateAndUseManifest(PreparedRequest& request)
        {
            if (!request.diskTarget.IsValid()) {
                return false;
            }

            if (const auto mapped = m_ResolvedRoots.find(request.rootKey);
                mapped != m_ResolvedRoots.end()) {
                request.compileKey = mapped->second;
                return true;
            }

            auto loaded = m_DiskCache.LoadManifest(
                request.diskTarget, request.rootRequestHash);
            if (!loaded) {
                DSM_CORE_WARN("Shader 依赖清单读取失败 {}: {}",
                    loaded.error().path.string(),
                    loaded.error().message);
                return false;
            }
            if (!*loaded) {
                return false;
            }

            const ShaderCacheDetail::ShaderDependencyManifest& manifest =
                **loaded;
            if (manifest.formatVersion !=
                    ShaderCacheDetail::kShaderCacheFormatVersion ||
                manifest.rootRequestHash != request.rootRequestHash ||
                manifest.dependencies.empty()) {
                return false;
            }

            bool mainFound = false;
            for (const auto& dependency : manifest.dependencies) {
                if (!ShaderCacheDetail::IsAllowedShaderDependency(
                        dependency.virtualPath, request.desc.fileName)) {
                    DSM_CORE_WARN(
                        "Shader 依赖清单包含非法路径 {}: {}",
                        request.desc.fileName,
                        dependency.virtualPath);
                    return false;
                }
                if (dependency.virtualPath == request.desc.fileName) {
                    mainFound = true;
                    const auto* main =
                        request.sources.Find(dependency.virtualPath);
                    if (main == nullptr ||
                        dependency.byteSize != main->bytes.size() ||
                        dependency.contentHash != main->contentHash) {
                        return false;
                    }
                    continue;
                }

                auto file = ShaderCacheDetail::LoadShaderSourceFile(
                    dependency.virtualPath);
                if (!file ||
                    dependency.byteSize != file->bytes.size() ||
                    dependency.contentHash != file->contentHash) {
                    return false;
                }
            }
            if (!mainFound) {
                return false;
            }

            const ShaderCacheDetail::StableHash128 dependencyHash =
                ShaderCacheDetail::ComputeDependencyHash(
                    manifest.dependencies);
            auto compileKey = ShaderCacheDetail::BuildShaderCompileKey(
                request.desc,
                m_Options,
                m_CompilerVersion,
                dependencyHash);
            if (!compileKey) {
                return false;
            }
            if (ShaderCacheDetail::ComputeShaderCompileKeyHash(*compileKey) !=
                manifest.compileKeyHash) {
                return false;
            }

            m_ResolvedRoots.insert_or_assign(request.rootKey, *compileKey);
            request.compileKey = std::move(*compileKey);
            return true;
        }

        CacheEntry* FindOrPublishEntry(
            ShaderCacheDetail::ShaderCompileKey compileKey,
            ShaderByteCode&& byteCode)
        {
            auto iterator = m_Entries.find(compileKey);
            if (iterator != m_Entries.end()) {
                return iterator->second.get();
            }
            auto entry = std::make_unique<CacheEntry>(
                compileKey, std::move(byteCode));
            CacheEntry* pointer = entry.get();
            m_Entries.emplace(std::move(compileKey), std::move(entry));
            return pointer;
        }

        std::expected<Acquisition, ShaderCompileError> AcquireEntry(
            const ShaderCompileDesc& desc)
        {
            RefreshContextIfNeeded();
            auto prepared = PrepareRequest(desc);
            if (!prepared) {
                ++m_Stats.failures;
                return std::unexpected(prepared.error());
            }
            PreparedRequest& request = *prepared;
            MaybeRunMaintenance(request);
            ValidateAndUseManifest(request);

            if (request.compileKey) {
                if (auto iterator = m_Entries.find(*request.compileKey);
                    iterator != m_Entries.end()) {
                    ++m_Stats.memoryHits;
                    return Acquisition{
                        .entry = iterator->second.get(),
                        .memoryHit = true
                    };
                }

                if (request.diskTarget.IsValid()) {
                    auto diskResult = m_DiskCache.LoadArtifact(
                        request.diskTarget, *request.compileKey);
                    if (!diskResult) {
                        DSM_CORE_WARN("Shader 磁盘缓存读取失败 {}: {}",
                            diskResult.error().path.string(),
                            diskResult.error().message);
                    }
                    else if (*diskResult) {
                        ++m_Stats.diskHits;
                        CacheEntry* entry = FindOrPublishEntry(
                            *request.compileKey,
                            std::move(**diskResult));
                        return Acquisition{
                            .entry = entry,
                            .memoryHit = false
                        };
                    }
                }
            }

            ++m_Stats.compilations;
            auto compiled = m_Compiler.CompileTracked(
                request.desc,
                m_Options,
                request.desc.fileName,
                request.sources);
            if (!compiled) {
                ++m_Stats.failures;
                return std::unexpected(compiled.error());
            }

            const ShaderCacheDetail::ShaderDependencyList dependencies =
                std::move(compiled->dependencies);
            const ShaderCacheDetail::StableHash128 dependencyHash =
                ShaderCacheDetail::ComputeDependencyHash(dependencies);
            auto compileKey = ShaderCacheDetail::BuildShaderCompileKey(
                request.desc,
                m_Options,
                m_CompilerVersion,
                dependencyHash);
            if (!compileKey) {
                ++m_Stats.failures;
                return std::unexpected(compileKey.error());
            }

            if (request.diskTarget.IsValid()) {
                const auto byteCodeView = std::span<const uint8_t>{
                    static_cast<const uint8_t*>(
                        compiled->byteCode.GetByteCode()),
                    static_cast<size_t>(
                        compiled->byteCode.GetByteCodeSize())
                };
                auto stored = m_DiskCache.StoreArtifact(
                    request.diskTarget, *compileKey, byteCodeView);
                if (!stored) {
                    DSM_CORE_WARN("Shader 产物写入失败 {}: {}",
                        stored.error().path.string(),
                        stored.error().message);
                }
                else {
                    ShaderCacheDetail::ShaderDependencyManifest manifest{
                        .formatVersion =
                            ShaderCacheDetail::kShaderCacheFormatVersion,
                        .rootRequestHash = request.rootRequestHash,
                        .compileKeyHash =
                            ShaderCacheDetail::ComputeShaderCompileKeyHash(
                                *compileKey),
                        .dependencies = dependencies
                    };
                    auto manifestStored = m_DiskCache.StoreManifest(
                        request.diskTarget, manifest);
                    if (!manifestStored) {
                        DSM_CORE_WARN("Shader 依赖清单写入失败 {}: {}",
                            manifestStored.error().path.string(),
                            manifestStored.error().message);
                    }
                    uint64_t manifestBytes = 80;
                    for (const auto& dependency : dependencies) {
                        manifestBytes += 28 + dependency.virtualPath.size();
                    }
                    NotifyDiskWrite(
                        request,
                        static_cast<uint64_t>(byteCodeView.size()) + 56 +
                            (manifestStored ? manifestBytes : 0));
                }
            }

            m_ResolvedRoots.insert_or_assign(request.rootKey, *compileKey);
            CacheEntry* entry = FindOrPublishEntry(
                *compileKey, std::move(compiled->byteCode));
            return Acquisition{
                .entry = entry,
                .memoryHit = false
            };
        }

        IDevice* const m_Device = nullptr;
        const std::thread::id m_OwnerThread{};
        ShaderCompiler m_Compiler{};
        const ShaderCompilerOptions m_Options{};
        const std::string m_CompilerVersion{};
        ShaderCacheDetail::ShaderDiskCache m_DiskCache{};

        ShaderCacheContext m_Context{};
        bool m_HasContext = false;
        uint64_t m_SourceRevision = 0;
        std::array<MaintenanceState, 2> m_Maintenance{};

        std::unordered_map<
            ShaderCacheDetail::ShaderCompileKey,
            std::unique_ptr<CacheEntry>,
            ShaderCacheDetail::ShaderCompileKeyHash> m_Entries{};
        std::unordered_map<
            ShaderCacheDetail::ShaderRootRequestKey,
            ShaderCacheDetail::ShaderCompileKey,
            ShaderCacheDetail::ShaderRootRequestKeyHash> m_ResolvedRoots{};
        ShaderCacheStats m_Stats{};
    };

    ShaderCache::ShaderCache(IDevice& device)
        : m_Impl(std::make_unique<Impl>(device)) {}

    ShaderCache::~ShaderCache() = default;

    std::expected<ShaderHandle, ShaderCompileError>
    ShaderCache::Get(const ShaderCompileDesc& desc)
    {
        return m_Impl->Get(desc);
    }

    ShaderHandle ShaderCache::GetOrThrow(const ShaderCompileDesc& desc)
    {
        auto result = Get(desc);
        if (!result) {
            DSM_CORE_ERROR("{}", ErrorMessage(result.error()));
            return nullptr;
        }
        return *result;
    }

    std::expected<ShaderByteCode, ShaderCompileError>
    ShaderCache::GetByteCode(const ShaderCompileDesc& desc)
    {
        return m_Impl->GetByteCode(desc);
    }

    void ShaderCache::InvalidateSources()
    {
        m_Impl->InvalidateSources();
    }

    ShaderCacheStats ShaderCache::GetStats() const noexcept
    {
        return m_Impl->GetStats();
    }

    void ShaderCache::ResetStats() noexcept
    {
        m_Impl->ResetStats();
    }
}
