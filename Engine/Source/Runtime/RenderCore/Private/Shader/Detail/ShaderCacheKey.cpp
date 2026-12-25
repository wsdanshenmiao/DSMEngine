#include "Shader/Detail/ShaderCacheKey.h"

#include "Utils/Utils.h"

#include <algorithm>
#include <format>

namespace DSM::ShaderCacheDetail {
    namespace {
        constexpr uint64_t kLowPrime = 1099511628211ull;
        constexpr uint64_t kHighPrime = 0x100000001b3ull;

        void WriteDefines(StableHasher128& hasher, const ShaderDefines& defines)
        {
            hasher.WriteUInt64(defines.GetDefines().size());
            for (const auto& [name, value] : defines.GetDefines()) {
                hasher.WriteString(Utility::WStringToUTF8(name));
                hasher.WriteString(Utility::WStringToUTF8(value));
            }
        }

        void WriteOptions(StableHasher128& hasher, const ShaderCompilerOptions& options)
        {
            hasher.WriteUInt64(options.debugInfo ? 1u : 0u);
            hasher.WriteUInt64(options.optimize ? 1u : 0u);
            hasher.WriteUInt64(options.warningsAsErrors ? 1u : 0u);
            hasher.WriteUInt64(options.strictMode ? 1u : 0u);
        }

        void WriteDesc(StableHasher128& hasher, const ShaderCompileDesc& desc)
        {
            hasher.WriteUInt64(static_cast<uint64_t>(desc.type));
            hasher.WriteUInt64(static_cast<uint64_t>(desc.mode));
            hasher.WriteString(desc.fileName);
            hasher.WriteString(desc.enterPoint);
            WriteDefines(hasher, desc.defines);
        }

        size_t MixHash(StableHash128 hash) noexcept
        {
            return static_cast<size_t>(
                hash.low ^ (hash.high + 0x9e3779b97f4a7c15ull +
                    (hash.low << 6) + (hash.low >> 2)));
        }
    }

    std::string StableHash128::ToHex() const
    {
        return std::format("{:016x}{:016x}", high, low);
    }

    void StableHasher128::WriteBytes(const void* data, size_t size)
    {
        const auto* bytes = static_cast<const uint8_t*>(data);
        for (size_t index = 0; index < size; ++index) {
            const uint64_t lowValue = bytes[index];
            const uint64_t highValue = bytes[index] ^ 0x9dull;
            m_Low = (m_Low ^ lowValue) * kLowPrime;
            m_High = (m_High ^ highValue) * kHighPrime;
        }
    }

    void StableHasher128::WriteUInt64(uint64_t value)
    {
        uint8_t bytes[sizeof(value)]{};
        for (size_t index = 0; index < sizeof(value); ++index) {
            bytes[index] = static_cast<uint8_t>((value >> (index * 8)) & 0xff);
        }
        WriteBytes(bytes, sizeof(bytes));
    }

    void StableHasher128::WriteString(std::string_view value)
    {
        WriteUInt64(value.size());
        WriteBytes(value.data(), value.size());
    }

    StableHash128 StableHasher128::Finish() const noexcept
    {
        return {m_Low, m_High};
    }

    size_t StableHash128Hasher::operator()(const StableHash128& hash) const noexcept
    {
        return MixHash(hash);
    }

    size_t ShaderCompileKeyHash::operator()(const ShaderCompileKey& key) const noexcept
    {
        return MixHash(ComputeShaderCompileKeyHash(key));
    }

    size_t ShaderRootRequestKeyHash::operator()(const ShaderRootRequestKey& key) const noexcept
    {
        return MixHash(ComputeShaderRootRequestKeyHash(key));
    }

    std::optional<ContentPaths::ShaderOrigin>
    GetShaderOrigin(std::string_view canonicalVirtualPath) noexcept
    {
        if (canonicalVirtualPath.starts_with("/EngineShaders/")) {
            return ContentPaths::ShaderOrigin::Engine;
        }
        if (canonicalVirtualPath.starts_with("/GameShaders/")) {
            return ContentPaths::ShaderOrigin::Project;
        }
        return std::nullopt;
    }

    std::expected<ShaderCompileDesc, ShaderCompileError>
    CanonicalizeShaderCompileDesc(const ShaderCompileDesc& desc)
    {
        if (desc.type == ShaderType::None || desc.fileName.empty()) {
            return std::unexpected(ShaderCompileError{
                .code = ShaderErrorCode::InvalidDesc,
                .virtualPath = desc.fileName,
                .entryPoint = desc.enterPoint,
                .diagnostic = "ShaderCompileDesc 缺少 type 或 fileName"
            });
        }

        const auto resolvedPath = ContentPaths::ResolveShader(desc.fileName);
        if (resolvedPath.empty()) {
            return std::unexpected(ShaderCompileError{
                .code = ShaderErrorCode::SourceNotFound,
                .virtualPath = desc.fileName,
                .entryPoint = desc.enterPoint,
                .diagnostic = "Shader 虚拟路径无法解析"
            });
        }

        // 先解析再反向映射，确保缓存身份始终是 canonical virtual path。
        const auto virtualPath = ContentPaths::ToVirtualPath(resolvedPath);
        if (!virtualPath) {
            return std::unexpected(ShaderCompileError{
                .code = ShaderErrorCode::SourceNotFound,
                .virtualPath = desc.fileName,
                .entryPoint = desc.enterPoint,
                .diagnostic = "Shader 物理路径无法映射回虚拟路径"
            });
        }

        ShaderCompileDesc canonicalDesc = desc;
        canonicalDesc.fileName = virtualPath->ToString();
        if (!GetShaderOrigin(canonicalDesc.fileName)) {
            return std::unexpected(ShaderCompileError{
                .code = ShaderErrorCode::SourceNotFound,
                .virtualPath = canonicalDesc.fileName,
                .entryPoint = canonicalDesc.enterPoint,
                .diagnostic = "Shader 必须位于 /EngineShaders/ 或 /GameShaders/"
            });
        }
        return canonicalDesc;
    }

    ShaderRootRequestKey BuildShaderRootRequestKey(
        const ShaderCompileDesc& canonicalDesc,
        const ShaderCompilerOptions& options,
        std::string_view compilerVersion,
        StableHash128 mainSourceHash)
    {
        return ShaderRootRequestKey{
            .desc = canonicalDesc,
            .options = options,
            .compilerVersion = std::string{compilerVersion},
            .mainSourceHash = mainSourceHash,
            .formatVersion = kShaderCacheFormatVersion
        };
    }

    std::expected<ShaderCompileKey, ShaderCompileError>
    BuildShaderCompileKey(
        const ShaderCompileDesc& canonicalDesc,
        const ShaderCompilerOptions& options,
        std::string_view compilerVersion,
        StableHash128 dependencyHash)
    {
        if (canonicalDesc.type == ShaderType::None) {
            return std::unexpected(ShaderCompileError{
                .code = ShaderErrorCode::InvalidDesc,
                .virtualPath = canonicalDesc.fileName,
                .entryPoint = canonicalDesc.enterPoint,
                .diagnostic = "Shader 编译描述缺少类型"
            });
        }
        if (!GetShaderOrigin(canonicalDesc.fileName)) {
            return std::unexpected(ShaderCompileError{
                .code = ShaderErrorCode::SourceNotFound,
                .virtualPath = canonicalDesc.fileName,
                .entryPoint = canonicalDesc.enterPoint,
                .diagnostic = "Shader 必须位于 /EngineShaders/ 或 /GameShaders/"
            });
        }

        return ShaderCompileKey{
            .desc = canonicalDesc,
            .dependencyHash = dependencyHash,
            .options = options,
            .compilerVersion = std::string{compilerVersion},
            .formatVersion = kShaderCacheFormatVersion
        };
    }

    StableHash128 ComputeDependencyHash(const ShaderDependencyList& dependencies)
    {
        std::vector<ShaderDependencyEntry> sorted = dependencies;
        std::sort(sorted.begin(), sorted.end(), [](const auto& left, const auto& right) {
            return left.virtualPath < right.virtualPath;
        });
        sorted.erase(
            std::unique(sorted.begin(), sorted.end(), [](const auto& left, const auto& right) {
                return left.virtualPath == right.virtualPath;
            }),
            sorted.end());

        StableHasher128 hasher{};
        hasher.WriteUInt64(kShaderDependencyHashVersion);
        hasher.WriteUInt64(sorted.size());
        for (const auto& entry : sorted) {
            hasher.WriteString(entry.virtualPath);
            hasher.WriteUInt64(entry.byteSize);
            hasher.WriteUInt64(entry.contentHash.low);
            hasher.WriteUInt64(entry.contentHash.high);
        }
        return hasher.Finish();
    }

    StableHash128 ComputeShaderRootRequestKeyHash(const ShaderRootRequestKey& key)
    {
        StableHasher128 hasher{};
        hasher.WriteUInt64(key.formatVersion);
        WriteDesc(hasher, key.desc);
        WriteOptions(hasher, key.options);
        hasher.WriteString(key.compilerVersion);
        hasher.WriteUInt64(key.mainSourceHash.low);
        hasher.WriteUInt64(key.mainSourceHash.high);
        return hasher.Finish();
    }

    StableHash128 ComputeShaderCompileKeyHash(const ShaderCompileKey& key)
    {
        StableHasher128 hasher{};
        hasher.WriteUInt64(key.formatVersion);
        WriteDesc(hasher, key.desc);
        hasher.WriteUInt64(key.dependencyHash.low);
        hasher.WriteUInt64(key.dependencyHash.high);
        WriteOptions(hasher, key.options);
        hasher.WriteString(key.compilerVersion);
        return hasher.Finish();
    }
}
