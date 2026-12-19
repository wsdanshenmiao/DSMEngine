#include "Runtime/Core/DSMEngineAPI.h"

// 保持 shared facade 拥有自己的翻译单元；核心实现由 DSMEngineCore 整库链接。
extern "C" DSMENGINE_API void DSMEngineModuleAnchor()
{
}
