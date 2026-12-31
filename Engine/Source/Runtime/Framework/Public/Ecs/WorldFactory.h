#pragma once

#include "BehaviourDiagnostics.h"
#include "Gameplay/World.h"

namespace DSM {

// 只在引擎侧创建 World；故障接收器按 World 独立保存，空函数表示丢弃诊断。
DSM_RUNTIME_API World CreateWorld(BehaviourFailureSink failureSink = {});

} // namespace DSM
