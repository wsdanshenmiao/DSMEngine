#pragma once
// RenderCore 内部缓存身份类型，不作为模块公共接口。
#ifndef __RENDER_SHADER_CACHE_KEY_H__
#define __RENDER_SHADER_CACHE_KEY_H__

#include "ContentPaths.h"
#include "Shader/ShaderTypes.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace DSM::ShaderCacheDetail {
    constexpr uint32_t kShaderCacheFormatVersion = 2;
    constexpr uint32_t kShaderDependencyHashVersion = 1;

    struct StableHash128
    {
        uint64_t low = 0;
        uint64_t high = 0;

        bool operator==(const StableHash128& other) const = default;
        [[nodiscard]] std::string ToHex() const;
    };

    class StableHasher128
    {
    public:
        void WriteBytes(const void* data, size_t size);
        void WriteUInt64(uint64_t value);
        void WriteString(std::string_view value);
        [[nodiscard]] StableHash128 Finish() const noexcept;

    private:
        uint64_t m_Low = 14695981039346656037ull;
        uint64_t m_High = 0x9e3779b97f4a7c15ull;
    };

    struct StableHash128Hasher
    {
        size_t operator()(const StableHash128& hash) const noexcept;
    };

    struct ShaderDependencyEntry
    {
        // 只记录 canonical 虚拟路径，保证缓存可以跨工作树和项目复用。
        std::string virtualPath{};
        uint64_t byteSize = 0;
        StableHash128 contentHash{};

        bool operator==(const ShaderDependencyEntry& other) const = default;
    };

    using ShaderDependencyList = std::vector<ShaderDependencyEntry>;

    struct ShaderCompileKey
    {
        // desc.fileName 是唯一的 canonical virtual path。
        ShaderCompileDesc desc{};
        StableHash128 dependencyHash{};
        ShaderCompilerOptions options{};
        std::string compilerVersion{};
        uint32_t formatVersion = kShaderCacheFormatVersion;

        bool operator==(const ShaderCompileKey& other) const = default;
    };

    struct ShaderRootRequestKey
    {
        // 根请求身份不依赖 include 集合，用于在编译前定位上一次依赖清单。
        ShaderCompileDesc desc{};
        ShaderCompilerOptions options{};
        std::string compilerVersion{};
        StableHash128 mainSourceHash{};
        uint32_t formatVersion = kShaderCacheFormatVersion;

        bool operator==(const ShaderRootRequestKey& other) const = default;
    };

    struct ShaderDependencyManifest
    {
        uint32_t formatVersion = kShaderCacheFormatVersion;
        StableHash128 rootRequestHash{};
        StableHash128 compileKeyHash{};
        ShaderDependencyList dependencies{};
    };

    struct ShaderCompileKeyHash
    {
        size_t operator()(const ShaderCompileKey& key) const noexcept;
    };

    struct ShaderRootRequestKeyHash
    {
        size_t operator()(const ShaderRootRequestKey& key) const noexcept;
    };

    [[nodiscard]] std::optional<ContentPaths::ShaderOrigin>
    GetShaderOrigin(std::string_view canonicalVirtualPath) noexcept;

    // 解析 VFS 权限并规范化主文件虚拟路径；后续 key 和清单只使用该结果。
    [[nodiscard]] std::expected<ShaderCompileDesc, ShaderCompileError>
    CanonicalizeShaderCompileDesc(const ShaderCompileDesc& desc);

    [[nodiscard]] ShaderRootRequestKey BuildShaderRootRequestKey(
        const ShaderCompileDesc& canonicalDesc,
        const ShaderCompilerOptions& options,
        std::string_view compilerVersion,
        StableHash128 mainSourceHash);

    [[nodiscard]] std::expected<ShaderCompileKey, ShaderCompileError>
    BuildShaderCompileKey(
        const ShaderCompileDesc& canonicalDesc,
        const ShaderCompilerOptions& options,
        std::string_view compilerVersion,
        StableHash128 dependencyHash);

    [[nodiscard]] StableHash128 ComputeDependencyHash(
        const ShaderDependencyList& dependencies);

    [[nodiscard]] StableHash128 ComputeShaderRootRequestKeyHash(
        const ShaderRootRequestKey& key);

    [[nodiscard]] StableHash128 ComputeShaderCompileKeyHash(
        const ShaderCompileKey& key);
}

#endif // !__RENDER_SHADER_CACHE_KEY_H__
