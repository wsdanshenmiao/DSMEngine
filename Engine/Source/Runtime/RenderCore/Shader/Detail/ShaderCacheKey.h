#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __RENDER_SHADER_CACHE_KEY_H__
#define __RENDER_SHADER_CACHE_KEY_H__

#include "Runtime/Core/ContentPaths.h"
#include "Runtime/RenderCore/Shader/ShaderTypes.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace DSM::ShaderCacheDetail {
    struct DSM_RUNTIME_API StableHash128
    {
        uint64_t low = 0;
        uint64_t high = 0;

        bool operator==(const StableHash128& other) const = default;
        [[nodiscard]] std::string ToHex() const;
    };

    class DSM_RUNTIME_API StableHasher128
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

    struct ShaderCompileKey
    {
        // desc.fileName 是唯一的 canonical virtual path。
        ShaderCompileDesc desc{};
        StableHash128 dependencyHash{};
        ShaderCompilerOptions options{};
        std::string compilerVersion{};
        uint32_t formatVersion = 1;

        bool operator==(const ShaderCompileKey& other) const = default;
    };

    struct ShaderMemoryKey
    {
        // generation 只隔离进程内条目，不写入磁盘 key。
        uint64_t projectGeneration = 0;
        ShaderCompileKey compile{};

        bool operator==(const ShaderMemoryKey& other) const = default;
    };

    struct DSM_RUNTIME_API ShaderCompileKeyHash
    {
        size_t operator()(const ShaderCompileKey& key) const noexcept;
    };

    struct DSM_RUNTIME_API ShaderMemoryKeyHash
    {
        size_t operator()(const ShaderMemoryKey& key) const noexcept;
    };

    DSM_RUNTIME_API std::optional<ContentPaths::ShaderOrigin>
    GetShaderOrigin(std::string_view canonicalVirtualPath) noexcept;

    DSM_RUNTIME_API std::expected<ShaderCompileKey, ShaderCompileError>
    BuildShaderCompileKey(
        const ShaderCompileDesc& desc,
        const ShaderCompilerOptions& options,
        std::string_view compilerVersion,
        StableHash128 dependencyHash);

    DSM_RUNTIME_API StableHash128 ComputeShaderCompileKeyHash(const ShaderCompileKey& key);
}

#endif // !__RENDER_SHADER_CACHE_KEY_H__
