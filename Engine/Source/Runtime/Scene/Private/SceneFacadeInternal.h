#pragma once

#include "ObjectHandle.h"

#include <memory>

namespace DSM
{
    class Scene;
    class SceneImpl;
    class GameObjectImpl;

    std::shared_ptr<SceneImpl> ResolveSceneHandle(SceneHandle handle) noexcept;
    std::shared_ptr<GameObjectImpl> ResolveGameObjectHandle(
        SceneHandle scene,
        ObjectHandle object) noexcept;
}
