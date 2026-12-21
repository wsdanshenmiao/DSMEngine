#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __RENDER_SHADER_DISK_CACHE_H__
#define __RENDER_SHADER_DISK_CACHE_H__

#include "Runtime/RenderCore/Shader/Detail/ShaderCacheKey.h"
#include "Runtime/RenderCore/Shader/ShaderTypes.h"

#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace DSM::ShaderCacheDetail {
    struct ShaderDiskCacheConfig
    {
        // 引擎 shader 的缓存目录
        std::filesystem::path engineCacheRoot{};
        // 项目 shader 的缓存目录
        std::filesystem::path projectIntermediateRoot{};
    };

    struct ShaderDiskCacheError
    {
        std::filesystem::path path{};
        std::string message{};
    };

    class DSM_RUNTIME_API ShaderDiskCache
    {
    public:
        explicit ShaderDiskCache(ShaderDiskCacheConfig config);

        void SetConfig(ShaderDiskCacheConfig config);

        // nullopt 表示未命中；返回 unexpected 表示文件存在但读取或校验环境出错。
        std::expected<std::optional<ShaderByteCode>, ShaderDiskCacheError>
        Load(const ShaderCompileKey& key) const;

        // 先写同目录临时文件，再原子发布到正式 key 路径。
        std::expected<void, ShaderDiskCacheError>
        Store(const ShaderCompileKey& key, std::span<const uint8_t> byteCode);

        // 引擎 shader 落到用户 DDC，项目 shader 落到项目 Intermediate。
        [[nodiscard]] std::filesystem::path ResolvePath(const ShaderCompileKey& key) const;

    private:
        ShaderDiskCacheConfig m_Config{};
    };
}

#endif // !__RENDER_SHADER_DISK_CACHE_H__
