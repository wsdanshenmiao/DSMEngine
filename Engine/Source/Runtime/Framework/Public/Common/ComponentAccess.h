#pragma once

#include <concepts>
#include <type_traits>
#include "Component/ComponentTraits.h"

namespace DSM {
// 组件是可由 EnTT 移动存储的普通数据；是否已注册由运行时 ComponentRegistry 判定。
template <typename T>
concept FrameworkComponent = std::is_object_v<std::remove_cvref_t<T>> &&
                             std::is_move_constructible_v<std::remove_cvref_t<T>> &&
                             std::destructible<std::remove_cvref_t<T>>;

template <typename T>
concept GameObjectReadableComponent = FrameworkComponent<T> &&
                                      ComponentTraits<std::remove_cvref_t<T>>::gameObject.readable;

template <typename T>
concept GameObjectMutableComponent = GameObjectReadableComponent<T> &&
                                     ComponentTraits<std::remove_cvref_t<T>>::gameObject.writable;

template <typename T>
concept GameObjectAddRemoveComponent =
    GameObjectReadableComponent<T> &&
    ComponentTraits<std::remove_cvref_t<T>>::gameObject.allowAddRemove;
} // namespace DSM
