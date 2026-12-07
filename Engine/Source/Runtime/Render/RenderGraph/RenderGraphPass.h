#pragma once
#ifndef __RENDER_GRAPH_PASS_H__
#define __RENDER_GRAPH_PASS_H__

#include <functional>

namespace DSM {
    class RenderGraphBuilder;
    class RenderGraphContext;

    // Setup 立即执行以收集资源声明；Execute 延迟到图执行阶段。
    using RGPassSetupFunction = std::function<void(RenderGraphBuilder&)>;
    using RGPassExecuteFunction = std::function<void(RenderGraphContext&)>;
}

#endif // !__RENDER_GRAPH_PASS_H__
