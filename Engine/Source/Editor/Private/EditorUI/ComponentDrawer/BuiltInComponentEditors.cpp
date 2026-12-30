#include "ComponentEditorRegistry.h"

#include "CameraDrawer.h"
#include "Component/Camera.h"
#include "Component/Light.h"
#include "Component/MeshRenderer.h"
#include "Component/Transform.h"
#include "LightDrawer.h"
#include "MeshRendererDrawer.h"
#include "TransformDrawer.h"

namespace DSM
{
    namespace
    {
        template <typename Drawer>
        std::unique_ptr<IComponentDrawer> CreateDrawer()
        {
            return std::make_unique<Drawer>();
        }
    }

    void RegisterBuiltInComponentEditors(ComponentEditorRegistry& registry)
    {
        registry.Register(
            "LocalTransform",
            &CreateDrawer<TransformDrawer>);
        registry.Register(
            "Camera",
            &CreateDrawer<CameraDrawer>);
        registry.Register(
            "Light",
            &CreateDrawer<LightDrawer>);
        registry.Register(
            "MeshRenderer",
            &CreateDrawer<MeshRendererDrawer>);
    }
}
