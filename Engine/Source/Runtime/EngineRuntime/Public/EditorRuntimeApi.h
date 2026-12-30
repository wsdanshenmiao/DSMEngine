#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "GameObject.h"
#include "World.h"

namespace DSM::Runtime {
DSM_RUNTIME_API void EditorBeginPlay();
DSM_RUNTIME_API void EditorEndPlay();
DSM_RUNTIME_API void EditorDispatchGui();

DSM_RUNTIME_API bool EditorImportModel(World world, const char* modelPath);
DSM_RUNTIME_API void* EditorGetMeshRendererFirstMaterial(GameObject object);
} // namespace DSM::Runtime
