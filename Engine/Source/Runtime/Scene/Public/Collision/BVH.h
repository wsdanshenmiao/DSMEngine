#pragma once
#ifndef __BVH_H__
#define __BVH_H__

#include "Collision/BoundingBox.h"
#include "GameObject.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <span>
#include <stack>
#include <unordered_map>

namespace DSM::Math {
    class BVHTree
    {
    public:
        struct BVHNode
        {
            AxisAlignedBox bounds;
            GameObject object;
            std::shared_ptr<BVHNode> left;
            std::shared_ptr<BVHNode> right;
            std::weak_ptr<BVHNode> parent;
            int height = 0;

            void Refit()
            {
                if (left != nullptr && right != nullptr) {
                    bounds = AxisAlignedBox::Union(left->bounds, right->bounds);
                    height = std::max(left->height, right->height) + 1;
                }
                else {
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
        explicit BVHTree(std::span<const GameObject> objects)
        {
            for (const GameObject object : objects) {
                InsertNode(object);
            }
        }

        std::shared_ptr<BVHNode> GetRoot() const { return m_Root; }
        auto& GetLeafNodes() { return m_LeafNodes; }
        const auto& GetLeafNodes() const { return m_LeafNodes; }

        std::shared_ptr<BVHNode> FindNode(GameObject object) const
        {
            if (!object.IsValid() || m_Root == nullptr) {
                return nullptr;
            }
            const auto found = m_LeafNodes.find(object.GetHandle().value);
            return found != m_LeafNodes.end() ? found->second : nullptr;
        }

        std::shared_ptr<BVHNode> InsertNode(GameObject object)
        {
            if (!object.IsValid()) {
                return nullptr;
            }
            const auto renderer = object.GetComponent<MeshRenderer>();
            const auto transform = object.GetComponent<TransformComponent>();
            if (!renderer.IsValid() || !transform.IsValid()) {
                return nullptr;
            }
            return InsertNode(object, renderer.GetWorldBounds());
        }

        std::shared_ptr<BVHNode> InsertNode(
            GameObject object,
            const AxisAlignedBox& bounds)
        {
            if (!object.IsValid()) {
                return nullptr;
            }
            if (const auto found = m_LeafNodes.find(object.GetHandle().value);
                found != m_LeafNodes.end()) {
                UpdateNode(found->second, bounds);
                return FindNode(object);
            }
            if (!bounds.IsValid()) {
                return nullptr;
            }

            auto sibling = FindBestNode(bounds);
            if (sibling == nullptr) {
                m_Root = std::make_shared<BVHNode>();
                m_Root->object = object;
                m_Root->bounds = bounds;
                m_LeafNodes[object.GetHandle().value] = m_Root;
                return m_Root;
            }

            auto newNode = std::make_shared<BVHNode>();
            newNode->object = object;
            newNode->bounds = bounds;

            auto oldParent = sibling->parent.lock();
            auto newParent = std::make_shared<BVHNode>();
            newParent->parent = oldParent;

            if (oldParent != nullptr) {
                if (oldParent->left == sibling) {
                    oldParent->left = newParent;
                }
                else {
                    oldParent->right = newParent;
                }
            }
            else {
                m_Root = newParent;
            }

            newParent->left = sibling;
            newParent->right = newNode;
            sibling->parent = newParent;
            newNode->parent = newParent;

            m_LeafNodes[object.GetHandle().value] = newNode;
            Balance(newParent);
            return newNode;
        }

        void RemoveNode(std::shared_ptr<BVHNode> node)
        {
            // 场景卸载后旧对象的 Scene 句柄可能已失效，但节点仍须按原始键移除；
            // 否则残留叶节点会在下一帧进入视锥列表并污染渲染资源查表。
            if (node == nullptr) {
                return;
            }
            const uint64_t key = node->object.GetHandle().value;
            if (key == 0) {
                return;
            }
            const auto found = m_LeafNodes.find(key);
            if (found == m_LeafNodes.end() || found->second != node) {
                return;
            }

            auto nodeParent = node->parent.lock();
            if (nodeParent == nullptr) {
                m_Root = nullptr;
                m_LeafNodes.erase(found);
                return;
            }

            auto otherChild = nodeParent->left == node
                ? nodeParent->right
                : nodeParent->left;
            auto parent = nodeParent->parent.lock();
            otherChild->parent = parent;
            if (parent != nullptr) {
                if (parent->left == nodeParent) {
                    parent->left = otherChild;
                }
                else {
                    parent->right = otherChild;
                }
            }
            else {
                m_Root = otherChild;
            }

            node->parent.reset();
            nodeParent->left.reset();
            nodeParent->right.reset();
            m_LeafNodes.erase(found);
            Balance(parent != nullptr ? parent : otherChild);
        }

        void RemoveNode(GameObject object)
        {
            RemoveNode(FindNode(object));
        }

        void UpdateNode(GameObject object)
        {
            const auto node = FindNode(object);
            if (node == nullptr) {
                return;
            }
            const auto renderer = object.GetComponent<MeshRenderer>();
            const auto transform = object.GetComponent<TransformComponent>();
            UpdateNode(
                node,
                renderer.IsValid() && transform.IsValid()
                    ? renderer.GetWorldBounds()
                    : AxisAlignedBox{});
        }

        void UpdateNode(std::shared_ptr<BVHNode> node)
        {
            if (node == nullptr || !node->object.IsValid()) {
                return;
            }
            const auto renderer = node->object.GetComponent<MeshRenderer>();
            const auto transform = node->object.GetComponent<TransformComponent>();
            UpdateNode(
                node,
                renderer.IsValid() && transform.IsValid()
                    ? renderer.GetWorldBounds()
                    : AxisAlignedBox{});
        }

        void UpdateNode(
            std::shared_ptr<BVHNode> node,
            const AxisAlignedBox& bounds)
        {
            if (node == nullptr || !node->object.IsValid()) {
                return;
            }
            const auto found = m_LeafNodes.find(node->object.GetHandle().value);
            if (found == m_LeafNodes.end() || found->second != node) {
                return;
            }
            if (!bounds.IsValid()) {
                RemoveNode(node);
                return;
            }

            auto parent = node->parent.lock();
            if (parent == nullptr || parent->bounds.Contains(bounds)) {
                node->bounds = bounds;
                Balance(parent);
            }
            else {
                const GameObject object = node->object;
                RemoveNode(node);
                InsertNode(object);
            }
        }

        void InsertOrUpdateNode(GameObject object)
        {
            if (!object.IsValid()) {
                return;
            }
            if (auto node = FindNode(object); node != nullptr) {
                UpdateNode(node);
            }
            else {
                InsertNode(object);
            }
        }

        void InsertOrUpdateNode(
            GameObject object,
            const AxisAlignedBox& bounds)
        {
            if (!object.IsValid()) {
                return;
            }
            if (auto node = FindNode(object); node != nullptr) {
                UpdateNode(node, bounds);
            }
            else {
                InsertNode(object, bounds);
            }
        }

    private:
        std::shared_ptr<BVHNode> FindBestNode(const AxisAlignedBox& bounds)
        {
            if (m_Root == nullptr) {
                return nullptr;
            }

            float bestCost = std::numeric_limits<float>::max();
            std::shared_ptr<BVHNode> sibling = nullptr;
            for (const auto& [key, node] : m_LeafNodes) {
                (void)key;
                float cost = AxisAlignedBox::Union(node->bounds, bounds).Area();
                auto parent = node->parent.lock();
                for (; parent != nullptr && cost < bestCost; parent = parent->parent.lock()) {
                    const auto newBounds = AxisAlignedBox::Union(parent->bounds, bounds);
                    cost += newBounds.Area() - parent->bounds.Area();
                }
                if (cost < bestCost && parent == nullptr) {
                    bestCost = cost;
                    sibling = node;
                }
            }
            return sibling;
        }

        std::shared_ptr<BVHNode> Rotate(std::shared_ptr<BVHNode> node, bool isRight)
        {
            if (node == nullptr) {
                return nullptr;
            }
            auto newRoot = isRight ? node->left : node->right;
            if (newRoot == nullptr) {
                return nullptr;
            }

            newRoot->parent = node->parent;
            if (auto parent = node->parent.lock(); parent != nullptr) {
                if (parent->left == node) {
                    parent->left = newRoot;
                }
                else {
                    parent->right = newRoot;
                }
            }
            else {
                m_Root = newRoot;
            }

            auto moveNode = isRight ? newRoot->right : newRoot->left;
            if (isRight) {
                newRoot->right = node;
                node->left = moveNode;
            }
            else {
                newRoot->left = node;
                node->right = moveNode;
            }
            node->parent = newRoot;
            if (moveNode != nullptr) {
                moveNode->parent = node;
            }

            node->Refit();
            newRoot->Refit();
            return newRoot;
        }

        std::shared_ptr<BVHNode> RotateRight(std::shared_ptr<BVHNode> node)
        {
            return Rotate(node, true);
        }

        std::shared_ptr<BVHNode> RotateLeft(std::shared_ptr<BVHNode> node)
        {
            return Rotate(node, false);
        }

        void Balance(std::shared_ptr<BVHNode> node)
        {
            while (node != nullptr) {
                node->Refit();
                const int factor = node->BalanceFactor();
                if (factor > 1) {
                    if (node->left->BalanceFactor() < 0) {
                        RotateLeft(node->left);
                    }
                    node = RotateRight(node);
                }
                else if (factor < -1) {
                    if (node->right->BalanceFactor() > 0) {
                        RotateRight(node->right);
                    }
                    node = RotateLeft(node);
                }
                node = node->parent.lock();
            }
        }

    private:
        std::shared_ptr<BVHNode> m_Root = nullptr;
        std::unordered_map<uint64_t, std::shared_ptr<BVHNode>> m_LeafNodes{};
    };
}

#endif
