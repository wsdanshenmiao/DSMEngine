#include "Runtime/RenderCore/Shader/Detail/ShaderCacheKey.h"

#include "Runtime/Core/Utils/Utils.h"

#include <format>

namespace DSM::ShaderCacheDetail {
    namespace {
        constexpr uint64_t kLowPrime = 1099511628211ull;
        constexpr uint64_t kHighPrime = 0x100000001b3ull;

        // 稳定 hash 不能依赖 std::hash，否则跨进程和工具链版本可能生成不同缓存文件名。
        void WriteString(StableHasher128& hasher, std::string_view value)
        {
            hasher.WriteString(value);
        }

        void WriteDefines(StableHasher128& hasher, const ShaderDefines& defines)
        {
            // ShaderDefines 使用有序 map，define 的写入顺序因此在进程间保持稳定。
            hasher.WriteUInt64(defines.GetDefines().size());
            for (const auto& [name, value] : defines.GetDefines()) {
                WriteString(hasher, Utility::WStringToUTF8(name));
                WriteString(hasher, Utility::WStringToUTF8(value));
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
            WriteString(hasher, desc.fileName);
            WriteString(hasher, desc.enterPoint);
            WriteDefines(hasher, desc.defines);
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

    size_t ShaderCompileKeyHash::operator()(const ShaderCompileKey& key) const noexcept
    {
        const auto hash = ComputeShaderCompileKeyHash(key);
        return static_cast<size_t>(hash.low ^ (hash.high + 0x9e3779b97f4a7c15ull +
            (hash.low << 6) + (hash.low >> 2)));
    }

    size_t ShaderMemoryKeyHash::operator()(const ShaderMemoryKey& key) const noexcept
    {
        const auto compileHash = ComputeShaderCompileKeyHash(key.compile);
        return static_cast<size_t>(
            compileHash.low ^ key.projectGeneration ^
            (compileHash.high + 0x9e3779b97f4a7c15ull));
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

    std::expected<ShaderCompileKey, ShaderCompileError>
    BuildShaderCompileKey(
        const ShaderCompileDesc& desc,
        const ShaderCompilerOptions& options,
        std::string_view compilerVersion,
        StableHash128 dependencyHash)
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

        // 先解析再反向映射，确保缓存身份始终是 canonical virtual path，而不是调用方输入。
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

        return ShaderCompileKey{
            .desc = std::move(canonicalDesc),
            .dependencyHash = dependencyHash,
            .options = options,
            .compilerVersion = std::string{compilerVersion},
            .formatVersion = 1
        };
    }

    StableHash128 ComputeShaderCompileKeyHash(const ShaderCompileKey& key)
    {
        // 以下字段共同决定编译产物语义；新增影响 DXC 输出的维度时必须同步写入这里。
        StableHasher128 hasher{};
        hasher.WriteUInt64(key.formatVersion);
        WriteDesc(hasher, key.desc);
        hasher.WriteUInt64(key.dependencyHash.low);
        hasher.WriteUInt64(key.dependencyHash.high);
        WriteOptions(hasher, key.options);
        WriteString(hasher, key.compilerVersion);
        return hasher.Finish();
    }
}
