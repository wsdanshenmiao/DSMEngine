# Render Runtime 规则

- 大范围或跨 Pass 修改前先读 `Docs/Architecture/RenderGraph.md`；已有 ExecPlan 时遵守 `PLANS.md` 的恢复读取协议。
- RenderGraph 是资源声明、生命周期、转换、屏障和队列提交的唯一协调入口。Pass 在 `Setup` 声明读写，在 `Execute` 只录制工作，不自行提交 command list。
- 修改 CPU/GPU 共享布局、Root Signature 或描述符规则时，同步检查两端定义并执行对应验证。
- 不恢复已删除的公共纹理槽、旧 Pass 分发路径或绕过 RenderGraph 的兼容分支。
- 修改 RenderGraph、TAA/MotionVector 或 Shader 缓存后，执行 Engine/RenderLab 构建并通过 `python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj` 与对应运行入口验证。
