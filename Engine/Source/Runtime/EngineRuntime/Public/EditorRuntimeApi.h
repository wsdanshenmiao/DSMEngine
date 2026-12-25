#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "GameObject.h"
#include "Scene.h"

namespace DSM::Runtime
{
    DSM_RUNTIME_API void EditorBeginPlay();
    DSM_RUNTIME_API void EditorEndPlay();
    DSM_RUNTIME_API void EditorDispatchSceneGui();

    DSM_RUNTIME_API bool EditorImportModel(Scene scene, const char* modelPath);
    DSM_RUNTIME_API void* EditorGetMeshRendererFirstMaterial(GameObject object);
}
