#pragma once
#ifndef __RENDER_SHADER_CACHE_H__
#define __RENDER_SHADER_CACHE_H__

#include "RHIShader.h"
#include "Shader/ShaderTypes.h"

#include <cstdint>
#include <expected>
#include <memory>

namespace DSM {
    class IDevice;

    struct ShaderCacheStats
    {
        uint64_t memoryHits = 0;
        uint64_t diskHits = 0;
        uint64_t compilations = 0;
        // 成功创建设备 Shader 对象的次数；命中已有 CacheEntry 不计入。
        uint64_t shaderCreations = 0;
        uint64_t failures = 0;
    };

    class ShaderCache
    {
    public:
        explicit ShaderCache(IDevice& device);
        ~ShaderCache();

        ShaderCache(const ShaderCache&) = delete;
        ShaderCache(ShaderCache&&) = delete;
        ShaderCache& operator=(const ShaderCache&) = delete;
        ShaderCache& operator=(ShaderCache&&) = delete;

        // 获取可提交给管线的设备 Shader；ShaderCache 只在创建它的主线程调用。
        std::expected<ShaderHandle, ShaderCompileError>
        Get(const ShaderCompileDesc& desc);

        ShaderHandle GetOrThrow(const ShaderCompileDesc& desc);

        // 只获取 DXIL，不创建设备 Shader，适合 shader library 等下游消费者。
        std::expected<ShaderByteCode, ShaderCompileError>
        GetByteCode(const ShaderCompileDesc& desc);

        // 同进程内 Shader 源码发生修改后显式调用；下一次请求重新校验依赖内容。
        void InvalidateSources();

        [[nodiscard]] ShaderCacheStats GetStats() const noexcept;
        void ResetStats() noexcept;

    private:
        class Impl;
        std::unique_ptr<Impl> m_Impl{};
    };
}

#endif // !__RENDER_SHADER_CACHE_H__
