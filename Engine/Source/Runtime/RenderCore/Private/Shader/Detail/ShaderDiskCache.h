#pragma once
// RenderCore 内部磁盘缓存实现接口。
#ifndef __RENDER_SHADER_DISK_CACHE_H__
#define __RENDER_SHADER_DISK_CACHE_H__

#include "Shader/Detail/ShaderCacheKey.h"
#include "Shader/ShaderTypes.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace DSM::ShaderCacheDetail {
    constexpr uint64_t kBytesPerMiB = 1024ull * 1024ull;

    struct ShaderDiskCacheTarget
    {
        std::filesystem::path cacheRoot{};
        uint64_t budgetBytes = 0;
        uint64_t maxEntryBytes = 0;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return !cacheRoot.empty() && budgetBytes > 0 && maxEntryBytes > 0;
        }
    };

    struct ShaderDiskCacheError
    {
        std::filesystem::path path{};
        std::string message{};
    };

    class ShaderDiskCache
    {
    public:
        ShaderDiskCache() = default;

        // 读取并校验格式版本 2 的 DXIL 产物；nullopt 表示 miss 或已安全删除损坏项。
        [[nodiscard]] std::expected<std::optional<ShaderByteCode>, ShaderDiskCacheError>
        LoadArtifact(
            const ShaderDiskCacheTarget& target,
            const ShaderCompileKey& key) const;

        // 先写同目录临时文件，再原子发布到 artifacts/<两位 hex>/<compileHash>.dxil。
        [[nodiscard]] std::expected<void, ShaderDiskCacheError>
        StoreArtifact(
            const ShaderDiskCacheTarget& target,
            const ShaderCompileKey& key,
            std::span<const uint8_t> byteCode) const;

        [[nodiscard]] std::expected<std::optional<ShaderDependencyManifest>, ShaderDiskCacheError>
        LoadManifest(
            const ShaderDiskCacheTarget& target,
            const StableHash128& rootRequestHash) const;

        // 清单按根请求定位并可原子替换；产物本身保持不可覆盖。
        [[nodiscard]] std::expected<void, ShaderDiskCacheError>
        StoreManifest(
            const ShaderDiskCacheTarget& target,
            const ShaderDependencyManifest& manifest) const;

        [[nodiscard]] std::filesystem::path ResolveArtifactPath(
            const std::filesystem::path& cacheRoot,
            const StableHash128& compileKeyHash) const;

        [[nodiscard]] std::filesystem::path ResolveManifestPath(
            const std::filesystem::path& cacheRoot,
            const StableHash128& rootRequestHash) const;

        // 清理旧平铺缓存、过期临时文件、孤儿项，并把超预算条目淘汰到低水位；
        // 返回维护后的 v2 缓存占用字节数。
        [[nodiscard]] uint64_t Maintain(const ShaderDiskCacheTarget& target) const;
    };
}

#endif // !__RENDER_SHADER_DISK_CACHE_H__
