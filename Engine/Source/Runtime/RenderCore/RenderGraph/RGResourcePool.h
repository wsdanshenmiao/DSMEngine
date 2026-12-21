#pragma once
#ifndef __RG_RESOURCE_POOL_H__
#define __RG_RESOURCE_POOL_H__

#include "Runtime/Graphics/Device.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace DSM {
    // 通用帧资源池：资源创建、布局比较和可池化策略全部由 Traits 决定。
    // Traits 需要提供 CanPool、Create、LayoutEquals 等接口
    // 每个 Bucket 对应一个 frame-in-flight 槽，避免资源在上游 GPU 帧完成前被复用。
    template <typename Traits>
    class RGResourcePool
    {
    public:
        using Resource = typename Traits::Resource;
        using Desc = typename Traits::Desc;

        struct Stats
        {
            uint64_t hits = 0;
            uint64_t misses = 0;
            uint64_t frameAcquires = 0;
            uint64_t residentBytes = 0;
            size_t residentResources = 0;

            double HitRate() const noexcept
            {
                const uint64_t total = hits + misses;
                return total == 0 ? 0.0 : double(hits) / double(total);
            }
        };

        // 帧首只归还同一并行槽位上一轮使用过的资源。
        void BeginFrame(uint64_t frameIndex, size_t framesInFlight)
        {
            const size_t poolCount = std::max<size_t>(framesInFlight, 1);
            if (m_Buckets.size() != poolCount) {
                Reset();
                m_Buckets.resize(poolCount);
            }

            m_FrameParity = static_cast<size_t>(frameIndex % poolCount);
            auto& bucket = m_Buckets[m_FrameParity];
            for (auto& entry : bucket.inUse) {
                bucket.free.push_back(std::move(entry));
            }
            bucket.inUse.clear();
            m_Stats.frameAcquires = 0;
        }

        Resource Acquire(IDevice* device, const Desc& desc)
        {
            ++m_Stats.frameAcquires;

            if (!Traits::CanPool(desc)) {
                ++m_Stats.misses;
                return Traits::Create(device, desc);
            }

            auto& bucket = m_Buckets[m_FrameParity];
            for (size_t i = 0; i < bucket.free.size(); ++i) {
                if (LayoutEquals(bucket.free[i].desc, desc)) {
                    auto resource = bucket.free[i].resource;
                    bucket.inUse.push_back(std::move(bucket.free[i]));
                    bucket.free.erase(bucket.free.begin() + static_cast<ptrdiff_t>(i));
                    ++m_Stats.hits;
                    return resource;
                }
            }

            ++m_Stats.misses;
            auto resource = Traits::Create(device, desc);
            if (resource == nullptr) {
                return Resource{};
            }
            const uint64_t bytes = Traits::GetResourceBytes(device, resource, desc);
            bucket.inUse.push_back({
                desc,
                resource,
                bytes });
            m_Stats.residentBytes += bytes;
            ++m_Stats.residentResources;
            return resource;
        }

        // Resize/设备重建后旧 RHI 对象全部失效。
        void Reset() noexcept
        {
            for (auto& bucket : m_Buckets) {
                bucket.free.clear();
                bucket.inUse.clear();
            }
            m_Stats.residentBytes = 0;
            m_Stats.residentResources = 0;
        }

        const Stats& GetStats() const noexcept { return m_Stats; }

        static bool LayoutEquals(const Desc& a, const Desc& b) noexcept
        {
            return Traits::LayoutEquals(a, b);
        }

    private:
        struct Entry
        {
            Desc desc{};
            Resource resource{};
            uint64_t bytes = 0;
        };

        struct Bucket
        {
            std::vector<Entry> free{};
            std::vector<Entry> inUse{};
        };

        std::vector<Bucket> m_Buckets{};
        size_t m_FrameParity = 0;
        Stats m_Stats{};
    };
}

#endif // !__RG_RESOURCE_POOL_H__
