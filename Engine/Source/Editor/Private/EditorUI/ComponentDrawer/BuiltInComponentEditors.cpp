#include "ComponentEditorRegistry.h"

#include "CameraDrawer.h"
#include "Component/ComponentTypeIds.h"
#include "LightDrawer.h"
#include "MeshRendererDrawer.h"
#include "NativeScriptDrawer.h"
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
        registry.Register(ComponentTypeIds::TransformKey, &CreateDrawer<TransformDrawer>);
        registry.Register(ComponentTypeIds::CameraKey, &CreateDrawer<CameraDrawer>);
        registry.Register(ComponentTypeIds::LightKey, &CreateDrawer<LightDrawer>);
        registry.Register(ComponentTypeIds::MeshRendererKey, &CreateDrawer<MeshRendererDrawer>);
        registry.Register(ComponentTypeIds::NativeScriptKey, &CreateDrawer<NativeScriptDrawer>);
    }
}
