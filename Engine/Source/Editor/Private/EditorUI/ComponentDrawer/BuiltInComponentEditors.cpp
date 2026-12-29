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
            ComponentTraits<LocalTransformData>::stableName,
            &CreateDrawer<TransformDrawer>);
        registry.Register(
            ComponentTraits<CameraData>::stableName,
            &CreateDrawer<CameraDrawer>);
        registry.Register(
            ComponentTraits<LightData>::stableName,
            &CreateDrawer<LightDrawer>);
        registry.Register(
            ComponentTraits<MeshRendererData>::stableName,
            &CreateDrawer<MeshRendererDrawer>);
    }
}
