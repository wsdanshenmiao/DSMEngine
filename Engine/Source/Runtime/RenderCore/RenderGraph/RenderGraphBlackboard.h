#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __RENDER_GRAPH_BLACKBOARD_H__
#define __RENDER_GRAPH_BLACKBOARD_H__

#include <memory>
#include <stdexcept>
#include <typeindex>
#include <unordered_map>
#include <utility>

namespace DSM {
    // 图作用域的类型化共享数据容器。
    // 适合帧参数和领域上下文，不应重新变成整帧 Texture/Buffer 句柄表。
    class DSM_RUNTIME_API RenderGraphBlackboard
    {
    public:
        RenderGraphBlackboard() = default;
        RenderGraphBlackboard(const RenderGraphBlackboard&) = delete;
        RenderGraphBlackboard& operator=(const RenderGraphBlackboard&) = delete;

        template <typename T, typename... TArgs>
        T& Create(TArgs&&... args)
        {
            const std::type_index type = typeid(T);
            auto& entry = m_Entries[type];
            entry = std::make_unique<Holder<T>>(std::forward<TArgs>(args)...);
            return static_cast<Holder<T>*>(entry.get())->value;
        }

        template <typename T>
        T* Get() const noexcept
        {
            const auto it = m_Entries.find(std::type_index(typeid(T)));
            if (it == m_Entries.end() || it->second == nullptr) {
                return nullptr;
            }
            return &static_cast<Holder<T>*>(it->second.get())->value;
        }

        template <typename T>
        T& GetChecked() const
        {
            T* value = Get<T>();
            if (value == nullptr) {
                throw std::logic_error("RenderGraphBlackboard entry is missing");
            }
            return *value;
        }

        template <typename T>
        bool Contains() const noexcept
        {
            return Get<T>() != nullptr;
        }

        void Clear() noexcept
        {
            m_Entries.clear();
        }

    private:
        struct HolderBase
        {
            virtual ~HolderBase() = default;
        };

        template <typename T>
        struct Holder final : HolderBase
        {
            template <typename... TArgs>
            explicit Holder(TArgs&&... args)
                : value(std::forward<TArgs>(args)...)
            {
            }

            T value;
        };

        std::unordered_map<std::type_index, std::unique_ptr<HolderBase>> m_Entries{};
    };
}

#endif // !__RENDER_GRAPH_BLACKBOARD_H__
