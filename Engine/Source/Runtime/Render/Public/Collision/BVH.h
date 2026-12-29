#pragma once
#ifndef __BVH_H__
#define __BVH_H__

#include "Collision/BoundingBox.h"
#include "FrameworkTypes.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <unordered_map>

namespace DSM::Math
{
    // Render 独占的包围盒层次树；叶子只记录 EntityId，不保存场景对象或资源所有权。
    class BVHTree
    {
    public:
        struct BVHNode
        {
            AxisAlignedBox bounds{};
            EntityId entity{};
            std::shared_ptr<BVHNode> left{};
            std::shared_ptr<BVHNode> right{};
            std::weak_ptr<BVHNode> parent{};
            int height{};

            void Refit()
            {
                if(left != nullptr && right != nullptr)
                {
                    bounds = AxisAlignedBox::Union(left->bounds, right->bounds);
                    height = std::max(left->height, right->height) + 1;
                }
                else
                {
                    height = 0;
                }
            }

            int BalanceFactor() const
            {
                return (left != nullptr ? left->height : 0) -
                    (right != nullptr ? right->height : 0);
            }
        };

        BVHTree() = default;

        std::shared_ptr<BVHNode> GetRoot() const noexcept { return m_Root; }
        auto& GetLeafNodes() noexcept { return m_LeafNodes; }
        const auto& GetLeafNodes() const noexcept { return m_LeafNodes; }

        std::shared_ptr<BVHNode> FindNode(EntityId entity) const
        {
            if(!entity.IsValid() || m_Root == nullptr)
            {
                return nullptr;
            }
            const auto found = m_LeafNodes.find(entity);
            return found != m_LeafNodes.end() ? found->second : nullptr;
        }

        std::shared_ptr<BVHNode> InsertNode(
            EntityId entity,
            const AxisAlignedBox& bounds)
        {
            if(!entity.IsValid())
            {
                return nullptr;
            }
            if(const auto found = m_LeafNodes.find(entity);
                found != m_LeafNodes.end())
            {
                UpdateNode(found->second, bounds);
                return FindNode(entity);
            }
            if(!bounds.IsValid())
            {
                return nullptr;
            }

            auto sibling = FindBestNode(bounds);
            if(sibling == nullptr)
            {
                m_Root = std::make_shared<BVHNode>();
                m_Root->entity = entity;
                m_Root->bounds = bounds;
                m_LeafNodes[entity] = m_Root;
                return m_Root;
            }

            auto newNode = std::make_shared<BVHNode>();
            newNode->entity = entity;
            newNode->bounds = bounds;

            auto oldParent = sibling->parent.lock();
            auto newParent = std::make_shared<BVHNode>();
            newParent->parent = oldParent;

            if(oldParent != nullptr)
            {
                if(oldParent->left == sibling)
                {
                    oldParent->left = newParent;
                }
                else
                {
                    oldParent->right = newParent;
                }
            }
            else
            {
                m_Root = newParent;
            }

            newParent->left = sibling;
            newParent->right = newNode;
            sibling->parent = newParent;
            newNode->parent = newParent;

            m_LeafNodes[entity] = newNode;
            Balance(newParent);
            return newNode;
        }

        void RemoveNode(std::shared_ptr<BVHNode> node)
        {
            if(node == nullptr || !node->entity.IsValid())
            {
                return;
            }
            const auto found = m_LeafNodes.find(node->entity);
            if(found == m_LeafNodes.end() || found->second != node)
            {
                return;
            }

            auto nodeParent = node->parent.lock();
            if(nodeParent == nullptr)
            {
                m_Root = nullptr;
                m_LeafNodes.erase(found);
                return;
            }

            auto otherChild = nodeParent->left == node
                ? nodeParent->right
                : nodeParent->left;
            auto parent = nodeParent->parent.lock();
            otherChild->parent = parent;
            if(parent != nullptr)
            {
                if(parent->left == nodeParent)
                {
                    parent->left = otherChild;
                }
                else
                {
                    parent->right = otherChild;
                }
            }
            else
            {
                m_Root = otherChild;
            }

            node->parent.reset();
            nodeParent->left.reset();
            nodeParent->right.reset();
            m_LeafNodes.erase(found);
            Balance(parent != nullptr ? parent : otherChild);
        }

        void UpdateNode(
            std::shared_ptr<BVHNode> node,
            const AxisAlignedBox& bounds)
        {
            if(node == nullptr || !node->entity.IsValid())
            {
                return;
            }
            const auto found = m_LeafNodes.find(node->entity);
            if(found == m_LeafNodes.end() || found->second != node)
            {
                return;
            }
            if(!bounds.IsValid())
            {
                RemoveNode(node);
                return;
            }

            auto parent = node->parent.lock();
            if(parent == nullptr || parent->bounds.Contains(bounds))
            {
                node->bounds = bounds;
                Balance(parent);
            }
            else
            {
                const EntityId entity = node->entity;
                RemoveNode(node);
                InsertNode(entity, bounds);
            }
        }

        void InsertOrUpdateNode(
            EntityId entity,
            const AxisAlignedBox& bounds)
        {
            if(!entity.IsValid())
            {
                return;
            }
            if(auto node = FindNode(entity); node != nullptr)
            {
                UpdateNode(node, bounds);
            }
            else
            {
                InsertNode(entity, bounds);
            }
        }

        void Clear() noexcept
        {
            m_Root.reset();
            m_LeafNodes.clear();
        }

    private:
        std::shared_ptr<BVHNode> FindBestNode(const AxisAlignedBox& bounds)
        {
            if(m_Root == nullptr)
            {
                return nullptr;
            }

            float bestCost = std::numeric_limits<float>::max();
            std::shared_ptr<BVHNode> sibling = nullptr;
            for(const auto& [entity, node] : m_LeafNodes)
            {
                (void)entity;
                float cost = AxisAlignedBox::Union(node->bounds, bounds).Area();
                auto parent = node->parent.lock();
                for(; parent != nullptr && cost < bestCost; parent = parent->parent.lock())
                {
                    const auto newBounds = AxisAlignedBox::Union(parent->bounds, bounds);
                    cost += newBounds.Area() - parent->bounds.Area();
                }
                if(cost < bestCost && parent == nullptr)
                {
                    bestCost = cost;
                    sibling = node;
                }
            }
            return sibling;
        }

        std::shared_ptr<BVHNode> Rotate(std::shared_ptr<BVHNode> node, bool isRight)
        {
            if(node == nullptr)
            {
                return nullptr;
            }
            auto newRoot = isRight ? node->left : node->right;
            if(newRoot == nullptr)
            {
                return nullptr;
            }

            newRoot->parent = node->parent;
            if(auto parent = node->parent.lock(); parent != nullptr)
            {
                if(parent->left == node)
                {
                    parent->left = newRoot;
                }
                else
                {
                    parent->right = newRoot;
                }
            }
            else
            {
                m_Root = newRoot;
            }

            auto moveNode = isRight ? newRoot->right : newRoot->left;
            if(isRight)
            {
                newRoot->right = node;
                node->left = moveNode;
            }
            else
            {
                newRoot->left = node;
                node->right = moveNode;
            }
            node->parent = newRoot;
            if(moveNode != nullptr)
            {
                moveNode->parent = node;
            }

            node->Refit();
            newRoot->Refit();
            return newRoot;
        }

        void Balance(std::shared_ptr<BVHNode> node)
        {
            while(node != nullptr)
            {
                node->Refit();
                const int factor = node->BalanceFactor();
                if(factor > 1)
                {
                    if(node->left->BalanceFactor() < 0)
                    {
                        Rotate(node->left, false);
                    }
                    node = Rotate(node, true);
                }
                else if(factor < -1)
                {
                    if(node->right->BalanceFactor() > 0)
                    {
                        Rotate(node->right, true);
                    }
                    node = Rotate(node, false);
                }
                node = node->parent.lock();
            }
        }

        std::shared_ptr<BVHNode> m_Root{};
        std::unordered_map<
            EntityId,
            std::shared_ptr<BVHNode>,
            EntityIdHash> m_LeafNodes{};
    };
}

#endif
