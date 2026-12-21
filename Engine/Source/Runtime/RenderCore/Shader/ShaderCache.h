#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __RENDER_SHADER_CACHE_H__
#define __RENDER_SHADER_CACHE_H__

#include "Runtime/Graphics/Shader.h"
#include "Runtime/RenderCore/Shader/ShaderTypes.h"

#include <cstdint>
#include <expected>
#include <memory>

namespace DSM {
    class IDevice;

    namespace ShaderCacheDetail {
        struct ShaderDiskCacheConfig;
    }

    struct ShaderCacheStats
    {
        uint64_t memoryHits = 0;
        uint64_t diskHits = 0;
        uint64_t compilations = 0;
        // 成功创建设备 Shader 对象的次数；命中已有 CacheEntry 不计入。
        uint64_t shaderCreations = 0;
        uint64_t failures = 0;
    };

    class DSM_RUNTIME_API ShaderCache
    {
    public:
        explicit ShaderCache(
            IDevice& device,
            const ShaderCacheDetail::ShaderDiskCacheConfig& diskConfig);
        ~ShaderCache();

        ShaderCache(const ShaderCache&) = delete;
        ShaderCache(ShaderCache&&) = delete;
        ShaderCache& operator=(const ShaderCache&) = delete;
        ShaderCache& operator=(ShaderCache&&) = delete;

        // 获取可提交给管线的设备 Shader；同 key 并发请求会合并编译与 handle 创建。
        std::expected<ShaderHandle, ShaderCompileError>
        Get(const ShaderCompileDesc& desc);

        ShaderHandle GetOrThrow(const ShaderCompileDesc& desc);

        // 只获取 DXIL，不创建设备 Shader，适合 shader library 等下游消费者。
        std::expected<ShaderByteCode, ShaderCompileError>
        GetByteCode(const ShaderCompileDesc& desc);

        // 项目上下文变化时清空 generation 绑定的内存条目，磁盘缓存继续按内容 key 复用。
        void OnProjectChanged(uint64_t generation);

        [[nodiscard]] ShaderCacheStats GetStats() const noexcept;
        void ResetStats() noexcept;

    private:
        class Impl;
        std::shared_ptr<Impl> m_Impl{};
    };
}

#endif // !__RENDER_SHADER_CACHE_H__
