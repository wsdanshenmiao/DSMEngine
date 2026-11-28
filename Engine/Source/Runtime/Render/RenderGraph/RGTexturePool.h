#pragma once
#ifndef __RG_TEXTURE_POOL_H__
#define __RG_TEXTURE_POOL_H__

#include "RenderGraphTypes.h"

#include "Runtime/Graphics/Device.h"
#include "Runtime/Graphics/Texture.h"

#include <cstdint>
#include <vector>

namespace DSM {
    // transient 纹理池：按 desc 精确匹配复用（不做堆别名/内存重叠）。
    //
    // 生命周期：pass 在 Setup 阶段 Acquire，帧末不单独释放；下一帧 BeginFrame 把
    // 「上上帧」用过的纹理整体归还到空闲表。两套空闲表按帧号奇偶交替，使一个纹理
    // 至少隔一帧才会被复用——前提是引擎同时最多 2 帧在 GPU 上执行（与 Present 的
    // backbuffer 数量一致）。若将来提高帧并行度，需要把 kFramePoolCount 同步调大。
    //
    // 明确不做：堆别名（同一段内存给生命周期不重叠的两个资源）。那需要 placed resource
    // 与手动 barrier 接管，收益是显存占用，代价是可读性，且与本轮「自动屏障」目标无关。
    class RGTexturePool
    {
    public:
        struct Stats
        {
            uint64_t hits = 0;          // 从池中命中（未新建物理纹理）
            uint64_t misses = 0;        // 新建物理纹理
            uint64_t frameAcquires = 0; // 本帧 Acquire 次数
            uint64_t residentBytes = 0; // 池内常驻显存估算（含在用 + 空闲）
            size_t residentTextures = 0;

            double HitRate() const noexcept
            {
                const uint64_t total = hits + misses;
                return total == 0 ? 0.0 : double(hits) / double(total);
            }
        };

        static constexpr size_t kFramePoolCount = 2;

        // 帧首调用：把「本奇偶位」上一轮用过的纹理归还空闲表，并重置本帧计数
        void BeginFrame(uint64_t frameIndex)
        {
            m_FrameParity = static_cast<size_t>(frameIndex % kFramePoolCount);
            auto& bucket = m_Buckets[m_FrameParity];
            for (auto& entry : bucket.inUse) {
                bucket.free.push_back(std::move(entry));
            }
            bucket.inUse.clear();
            m_Stats.frameAcquires = 0;
        }

        TextureHandle Acquire(IDevice* device, const TextureDesc& desc)
        {
            auto& bucket = m_Buckets[m_FrameParity];
            ++m_Stats.frameAcquires;

            for (size_t i = 0; i < bucket.free.size(); ++i) {
                if (LayoutEquals(bucket.free[i].desc, desc)) {
                    auto texture = bucket.free[i].texture;
                    bucket.inUse.push_back(std::move(bucket.free[i]));
                    bucket.free.erase(bucket.free.begin() + static_cast<ptrdiff_t>(i));
                    ++m_Stats.hits;
                    return texture;
                }
            }

            ++m_Stats.misses;
            auto texture = device->CreateTexture(desc);
            Entry entry{ desc, texture, EstimateTextureBytes(desc) };
            m_Stats.residentBytes += entry.bytes;
            ++m_Stats.residentTextures;
            bucket.inUse.push_back(std::move(entry));
            return texture;
        }

        // resize / 设备重建：彻底丢弃，下一次 Acquire 重新分配
        void Reset() noexcept
        {
            for (auto& bucket : m_Buckets) {
                bucket.free.clear();
                bucket.inUse.clear();
            }
            m_Stats.residentBytes = 0;
            m_Stats.residentTextures = 0;
        }

        const Stats& GetStats() const noexcept { return m_Stats; }

        static bool LayoutEquals(const TextureDesc& a, const TextureDesc& b) noexcept
        {
            return a.width == b.width && a.height == b.height && a.depth == b.depth
                && a.arraySize == b.arraySize && a.mipLevels == b.mipLevels
                && a.sampleCount == b.sampleCount && a.sampleQuality == b.sampleQuality
                && a.format == b.format && a.dimension == b.dimension
                && a.isRenderTarget == b.isRenderTarget && a.isUAV == b.isUAV
                && a.isTypeless == b.isTypeless;
        }

        // 粗略估算：不含 mip 尾巴与对齐，仅用于统计口径一致（同一算法前后可比）
        static uint64_t EstimateTextureBytes(const TextureDesc& desc) noexcept
        {
            // 只覆盖引擎实际用到的格式，其余按 32 bit 估算
            uint64_t bitsPerTexel = 32;
            switch (desc.format) {
            case Format::R8_UNORM: case Format::R8_SNORM:
                bitsPerTexel = 8; break;
            case Format::RG8_UNORM: case Format::RG8_SNORM:
            case Format::R16_FLOAT: case Format::R16_SNORM: case Format::R16_UNORM:
            case Format::RG16_SNORM: case Format::RG16_FLOAT:
                bitsPerTexel = 16; break;
            case Format::R11G11B10_FLOAT:
            case Format::R32_FLOAT: case Format::R32_UINT:
            case Format::RGBA8_UNORM: case Format::SRGBA8_UNORM: case Format::BGRA8_UNORM:
                bitsPerTexel = 32; break;
            case Format::RGBA16_FLOAT:
                bitsPerTexel = 64; break;
            default:
                bitsPerTexel = 32; break;
            }
            const uint64_t texels = uint64_t(desc.width) * uint64_t(desc.height)
                * uint64_t(desc.depth) * uint64_t(desc.arraySize);
            return texels * bitsPerTexel / 8;
        }

    private:
        struct Entry
        {
            TextureDesc desc{};
            TextureHandle texture{};
            uint64_t bytes = 0;
        };

        struct Bucket
        {
            std::vector<Entry> free{};
            std::vector<Entry> inUse{};
        };

        Bucket m_Buckets[kFramePoolCount]{};
        size_t m_FrameParity = 0;
        Stats m_Stats{};
    };
}

#endif // !__RG_TEXTURE_POOL_H__
