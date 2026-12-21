#include "Runtime/RenderCore/Shader/ShaderCache.h"

#include "Runtime/Core/ContentPaths.h"
#include "Runtime/Core/Macro.h"
#include "Runtime/Graphics/Device.h"
#include "Runtime/RenderCore/Shader/Detail/ShaderCacheKey.h"
#include "Runtime/RenderCore/Shader/Detail/ShaderDiskCache.h"
#include "Runtime/RenderCore/Shader/ShaderCompiler.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace DSM {
    namespace {
        using CompileResult = std::expected<ShaderByteCode, ShaderCompileError>;

        std::optional<ShaderCacheDetail::StableHash128>
            HashSourceTree(const std::filesystem::path& root)
        {
            // 当前使用来源树整体 hash 优先保证依赖正确性；相对路径和文件内容共同参与计算。
            if (root.empty() || !std::filesystem::is_directory(root)) {
                return std::nullopt;
            }

            std::vector<std::filesystem::path> files{};
            std::error_code error;
            for (auto iterator = std::filesystem::recursive_directory_iterator(root, error);
                 iterator != std::filesystem::recursive_directory_iterator();
                 iterator.increment(error)) {
                if (error) {
                    return std::nullopt;
                }
                if (!iterator->is_regular_file()) {
                    continue;
                }
                const auto extension = iterator->path().extension();
                if (extension == ".hlsl" || extension == ".hlsli" || extension == ".h") {
                    files.push_back(iterator->path());
                }
            }
            std::sort(files.begin(), files.end());

            ShaderCacheDetail::StableHasher128 hasher{};
            for (const auto& file : files) {
                const auto relativePath = file.lexically_relative(root).generic_string();
                hasher.WriteString(relativePath);
                std::ifstream input{ file, std::ios::binary };
                if (!input) {
                    return std::nullopt;
                }
                const std::string content{
                    std::istreambuf_iterator<char>{ input },
                    std::istreambuf_iterator<char>{}};
                hasher.WriteUInt64(content.size());
                hasher.WriteBytes(content.data(), content.size());
            }
            return hasher.Finish();
        }

        ShaderCacheDetail::StableHash128 CombineHashes(
            const ShaderCacheDetail::StableHash128& engineHash,
            const ShaderCacheDetail::StableHash128* projectHash)
        {
            ShaderCacheDetail::StableHasher128 hasher{};
            hasher.WriteUInt64(engineHash.low);
            hasher.WriteUInt64(engineHash.high);
            if (projectHash != nullptr) {
                hasher.WriteUInt64(projectHash->low);
                hasher.WriteUInt64(projectHash->high);
            }
            return hasher.Finish();
        }

        std::string ErrorMessage(const ShaderCompileError& error)
        {
            return std::format(
                "Shader 处理失败 [{}] {}:{}: {}",
                static_cast<int>(error.code),
                error.virtualPath,
                error.entryPoint,
                error.diagnostic);
        }
    }

    class ShaderCache::Impl
    {
    public:
        Impl(IDevice& device, const ShaderCacheDetail::ShaderDiskCacheConfig& diskConfig)
            : m_Device(&device),
              m_Options(ShaderCompiler::GetDefaultOptions()),
              m_CompilerVersion(m_Compiler.GetVersion()),
              m_EngineHash(HashSourceTree(ContentPaths::GetEngineShaderRoot())),
              m_Generation(ContentPaths::GetProjectGeneration()),
              m_DiskCache(diskConfig)
        {
            if (!m_EngineHash) {
                DSM_CORE_WARN("引擎 Shader 源树无法完整读取，引擎/项目磁盘缓存将禁用");
            }
        }

        std::expected<ShaderHandle, ShaderCompileError> Get(const ShaderCompileDesc& desc)
        {
            // 等待编译或创建设备对象期间项目可能切换；遇到 stale 时按新 generation 重试。
            while (true) {
                auto entryResult = AcquireEntry(desc);
                if (!entryResult) {
                    if (entryResult.error().code == ShaderErrorCode::StaleGeneration) {
                        continue;
                    }
                    return std::unexpected(entryResult.error());
                }

                const auto& entry = *entryResult;
                // 固定锁顺序为 shaderMutex -> m_Mutex，且只串行同一 CacheEntry 的设备对象创建。
                std::lock_guard shaderLock{ entry->shaderMutex };
                {
                    std::lock_guard lock{ m_Mutex };
                    if (entry->key.projectGeneration != m_Generation) {
                        continue;
                    }
                    if (entry->shader != nullptr) {
                        return entry->shader;
                    }
                }

                const auto& compileDesc = entry->key.compile.desc;
                auto shader = m_Device->CreateShader(
                    ShaderDesc{}
                        .SetShaderType(compileDesc.type)
                        .SetEntryName(compileDesc.enterPoint)
                        .SetDebugName(compileDesc.enterPoint),
                    entry->byteCode.GetByteCode(),
                    entry->byteCode.GetByteCodeSize());
                if (shader == nullptr) {
                    std::lock_guard lock{ m_Mutex };
                    if (entry->key.projectGeneration != m_Generation) {
                        continue;
                    }
                    ++m_Stats.failures;
                    return std::unexpected(ShaderCompileError{
                        .code = ShaderErrorCode::CreateShaderFailed,
                        .virtualPath = compileDesc.fileName,
                        .entryPoint = compileDesc.enterPoint,
                        .diagnostic = "IDevice::CreateShader 返回空 handle"
                    });
                }

                std::lock_guard lock{ m_Mutex };
                if (entry->key.projectGeneration != m_Generation) {
                    continue;
                }
                entry->shader = shader;
                ++m_Stats.shaderCreations;
                return entry->shader;
            }
        }

        std::expected<ShaderByteCode, ShaderCompileError> GetByteCode(const ShaderCompileDesc& desc)
        {
            while(true) {
                auto entry = AcquireEntry(desc);
                if (!entry) {
                    if (entry.error().code == ShaderErrorCode::StaleGeneration) {
                        continue;
                    }
                    return std::unexpected(entry.error());
                }

                std::lock_guard lock{ m_Mutex };
                if ((*entry)->key.projectGeneration != m_Generation) {
                    continue;
                }
                return (*entry)->byteCode;
            }
        }

        void OnProjectChanged(uint64_t generation)
        {
            {
                std::lock_guard lock{ m_Mutex };
                if (m_Generation == generation) {
                    return;
                }

                // project 更改后清理缓存
                m_Generation = generation;
                m_Entries.clear();
                m_ProjectHash.reset();
                m_ProjectHashGeneration = generation;
            }

            // 内存条目带有 generation，磁盘路径则跟随新的引擎 DDC 和项目 Intermediate 根。
            ShaderCacheDetail::ShaderDiskCacheConfig config{};
            const auto derivedRoot = ContentPaths::GetUserDerivedDataRoot();
            if (!derivedRoot.empty()) {
                config.engineCacheRoot = derivedRoot / "ShaderCache";
            }
            const auto& projectRoot = ContentPaths::GetProjectRoot();
            if (!projectRoot.empty()) {
                config.projectIntermediateRoot = projectRoot / "Intermediate";
            }
            m_DiskCache.SetConfig(std::move(config));
        }

        ShaderCacheStats GetStats() const noexcept
        {
            std::lock_guard lock{ m_Mutex };
            return m_Stats;
        }

        void ResetStats() noexcept
        {
            std::lock_guard lock{ m_Mutex };
            m_Stats = {};
        }

    private:
        // 缓存的 shader
        struct CacheEntry
        {
            ShaderCacheDetail::ShaderMemoryKey key{};
            ShaderByteCode byteCode;
            ShaderHandle shader{};
            uint64_t lastAccessFrame = 0;
            // 不同 shader key 仍可并行创建；这里仅阻止同一 key 重复调用 CreateShader。
            mutable std::mutex shaderMutex{};

            CacheEntry(
                const ShaderCacheDetail::ShaderMemoryKey& memoryKey,
                ShaderByteCode&& value)
                : key(memoryKey), byteCode(std::move(value)) {}
        };

        struct InFlightCompile
        {
            std::promise<CompileResult> promise{};
            std::shared_future<CompileResult> future{};
        };

        struct PreparedRequest
        {
            ShaderCacheDetail::ShaderMemoryKey memoryKey{};
            bool diskCacheable = false;
        };

        ShaderCacheDetail::StableHash128 GetDependencyHash(
            const ShaderCompileDesc& desc,
            bool& diskCacheable)
        {
            // 引擎 shader 不依赖项目树；项目 shader 可能 include 两侧，因此合并两份来源 hash。
            const auto origin = ShaderCacheDetail::GetShaderOrigin(desc.fileName);
            if (!origin || !m_EngineHash) {
                diskCacheable = false;
                return {};
            }

            if (*origin == ContentPaths::ShaderOrigin::Engine) {
                diskCacheable = true;
                return *m_EngineHash;
            }

            const auto projectHash = GetProjectSourceHash();
            if (!projectHash) {
                diskCacheable = false;
                return {};
            }
            diskCacheable = true;
            return CombineHashes(*m_EngineHash, &*projectHash);
        }

        std::optional<ShaderCacheDetail::StableHash128> GetProjectSourceHash()
        {
            {
                std::lock_guard lock{ m_Mutex };
                if (m_ProjectHashGeneration == m_Generation && m_ProjectHash) {
                    return m_ProjectHash;
                }
            }

            const auto generation = ContentPaths::GetProjectGeneration();
            // 每个 generation 只扫描一次；当前不支持同一进程内的 shader 热重载检测。
            auto hash = HashSourceTree(ContentPaths::GetProjectShaderRoot());
            if (!hash) {
                return std::nullopt;
            }

            std::lock_guard lock{ m_Mutex };
            if (m_Generation == generation) {
                m_ProjectHash = hash;
                m_ProjectHashGeneration = generation;
            }
            return hash;
        }

        void SyncProjectGeneration()
        {
            const uint64_t generation = ContentPaths::GetProjectGeneration();
            bool changed = false;
            {
                std::lock_guard lock{ m_Mutex };
                changed = m_Generation != generation;
            }
            if (changed) {
                OnProjectChanged(generation);
            }
        }

        std::expected<PreparedRequest, ShaderCompileError>
        PrepareRequest(const ShaderCompileDesc& desc)
        {
            SyncProjectGeneration();

            auto keyResult = ShaderCacheDetail::BuildShaderCompileKey(
                desc, m_Options, m_CompilerVersion, {});
            if (!keyResult) {
                return std::unexpected(keyResult.error());
            }

            bool diskCacheable = false;
            keyResult->dependencyHash = GetDependencyHash(keyResult->desc, diskCacheable);
            if (m_DiskCache.ResolvePath(*keyResult).empty()) {
                diskCacheable = false;
            }

            ShaderCacheDetail::ShaderMemoryKey memoryKey{};
            {
                std::lock_guard lock{ m_Mutex };
                memoryKey.projectGeneration = m_Generation;
            }
            memoryKey.compile = std::move(*keyResult);
            return PreparedRequest{
                .memoryKey = std::move(memoryKey),
                .diskCacheable = diskCacheable
            };
        }

        std::shared_ptr<CacheEntry> PublishEntry(
            const ShaderCacheDetail::ShaderMemoryKey& memoryKey,
            const ShaderByteCode& byteCode)
        {
            // 调用方必须持有 m_Mutex，保证条目表查询与发布处于同一临界区。
            auto entry = std::make_shared<CacheEntry>(memoryKey, ShaderByteCode{ byteCode });
            m_Entries[memoryKey] = entry;
            return entry;
        }

        std::expected<std::shared_ptr<CacheEntry>, ShaderCompileError>
        AcquireEntry(const ShaderCompileDesc& desc)
        {
            auto prepared = PrepareRequest(desc);
            if (!prepared) {
                std::lock_guard lock{ m_Mutex };
                ++m_Stats.failures;
                return std::unexpected(prepared.error());
            }

            std::shared_ptr<InFlightCompile> inFlight{};
            std::shared_future<CompileResult> pending{};
            bool leader = false;
            // 短锁只维护内存表和 in-flight 状态，磁盘读取与 DXC 编译都在锁外执行。
            {
                std::lock_guard lock{ m_Mutex };
                // 有缓存则直接返回
                if (auto iterator = m_Entries.find(prepared->memoryKey);
                    iterator != m_Entries.end()) {
                    ++m_Stats.memoryHits;
                    return iterator->second;
                }
                
                if (auto iterator = m_InFlight.find(prepared->memoryKey);
                    iterator != m_InFlight.end()) {
                    pending = iterator->second->future;
                }
                else {
                    inFlight = std::make_shared<InFlightCompile>();
                    inFlight->future = inFlight->promise.get_future().share();
                    m_InFlight[prepared->memoryKey] = inFlight;
                    leader = true;
                }
            }

            // follower 线程等待共享 future 并将结果返回
            if (!leader) {
                auto result = pending.get();
                if (!result) {
                    return std::unexpected(result.error());
                }

                std::lock_guard lock{ m_Mutex };
                if (auto iterator = m_Entries.find(prepared->memoryKey);
                    iterator == m_Entries.end()) {
                    // 将编译好的 shader 插入条目表中
                    if (prepared->memoryKey.projectGeneration != m_Generation) {
                        return std::unexpected(ShaderCompileError{
                            .code = ShaderErrorCode::StaleGeneration,
                            .virtualPath = desc.fileName,
                            .entryPoint = desc.enterPoint,
                            .diagnostic = "项目 generation 已变化"
                        });
                    }
                    ++m_Stats.memoryHits;
                    return PublishEntry(prepared->memoryKey, *result);
                }
                else{
                    // 其他线程已经插入到条目表中，直接返回
                    ++m_Stats.memoryHits;
                    return iterator->second;
                }
            }

            // leader 线程负责编译 shader 按“磁盘 -> DXC -> 磁盘发布”的顺序生成唯一结果
            std::optional<ShaderByteCode> byteCode{};
            std::optional<ShaderCompileError> compileError{};
            // 若磁盘中已经有编译好的 shader 则优先读取以省去编译的时间
            if (prepared->diskCacheable) {
                auto diskResult = m_DiskCache.Load(prepared->memoryKey.compile);
                if (!diskResult) {
                    DSM_CORE_WARN("Shader 磁盘缓存读取失败 {}: {}",
                        diskResult.error().path.string(), diskResult.error().message);
                }
                else if (*diskResult) {
                    byteCode.emplace(std::move(**diskResult));
                    std::lock_guard lock{ m_Mutex };
                    ++m_Stats.diskHits;
                }
            }

            // 没有从磁盘成功获取 shader 则执行 shader 的编译
            if (!byteCode) {
                {
                    std::lock_guard lock{ m_Mutex };
                    ++m_Stats.compilations;
                }
                auto compiled = m_Compiler.Compile(prepared->memoryKey.compile.desc, m_Options);
                if (!compiled) {
                    compileError = std::move(compiled.error());
                }
                else {
                    if (prepared->diskCacheable) {
                        auto storeResult = m_DiskCache.Store(
                            prepared->memoryKey.compile,
                            std::span<const uint8_t>{
                                static_cast<const uint8_t*>(compiled->GetByteCode()),
                                static_cast<size_t>(compiled->GetByteCodeSize())});
                        if (!storeResult) {
                            DSM_CORE_WARN("Shader 磁盘缓存写入失败 {}: {}",
                                storeResult.error().path.string(), storeResult.error().message);
                        }
                    }
                    byteCode.emplace(std::move(*compiled));
                }
            }

            std::shared_ptr<CacheEntry> published{};
            {
                // generation 校验与 future 唤醒放在同一锁内，避免旧项目结果在切换后发布。
                std::lock_guard lock{ m_Mutex };
                if (prepared->memoryKey.projectGeneration != m_Generation) {
                    byteCode.reset();
                    compileError = ShaderCompileError{
                        .code = ShaderErrorCode::StaleGeneration,
                        .virtualPath = prepared->memoryKey.compile.desc.fileName,
                        .entryPoint = prepared->memoryKey.compile.desc.enterPoint,
                        .diagnostic = "Shader 编译完成时项目 generation 已变化"
                    };
                }
                if (byteCode) {
                    published = PublishEntry(prepared->memoryKey, *byteCode);
                }
                else if (compileError->code != ShaderErrorCode::StaleGeneration) {
                    ++m_Stats.failures;
                }
                if (auto iterator = m_InFlight.find(prepared->memoryKey);
                    iterator != m_InFlight.end() && iterator->second == inFlight) {
                    m_InFlight.erase(iterator);
                }
                if (byteCode) {
                    inFlight->promise.set_value(CompileResult{ *byteCode });
                }
                else {
                    inFlight->promise.set_value(std::unexpected(*compileError));
                }
            }

            if (compileError) {
                return std::unexpected(*compileError);
            }
            return published;
        }

        IDevice* const m_Device = nullptr;
        ShaderCompiler m_Compiler{};
        const ShaderCompilerOptions m_Options{};
        const std::string m_CompilerVersion{};
        std::optional<ShaderCacheDetail::StableHash128> m_EngineHash{};
        std::optional<ShaderCacheDetail::StableHash128> m_ProjectHash{};
        uint64_t m_ProjectHashGeneration = 0;
        uint64_t m_Generation = 0;
        ShaderCacheDetail::ShaderDiskCache m_DiskCache;

        // 保护 m_Entries、m_InFlight、m_Stats 和项目 generation/hash 对应的内存状态。
        mutable std::mutex m_Mutex{};
        std::unordered_map<
            ShaderCacheDetail::ShaderMemoryKey,
            std::shared_ptr<CacheEntry>,
            ShaderCacheDetail::ShaderMemoryKeyHash> m_Entries{};
        std::unordered_map<
            ShaderCacheDetail::ShaderMemoryKey,
            std::shared_ptr<InFlightCompile>,
            ShaderCacheDetail::ShaderMemoryKeyHash> m_InFlight{};
        ShaderCacheStats m_Stats{};
    };

    ShaderCache::ShaderCache(
        IDevice& device,
        const ShaderCacheDetail::ShaderDiskCacheConfig& diskConfig)
        : m_Impl(std::make_shared<Impl>(device, diskConfig)) {}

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

    void ShaderCache::OnProjectChanged(uint64_t generation)
    {
        m_Impl->OnProjectChanged(generation);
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
