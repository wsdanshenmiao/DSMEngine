# 项目 Skills

当某个工作流足够高频、值得维护时，可以在这里沉淀 DSMEngine 项目本地 Skill。

## 已安装

当前通过 `skills` CLI 安装到项目内，版本和内容哈希记录在根目录
`skills-lock.json`：

- `xmake-commands`：Xmake 配置、构建、运行和检查命令。
- `xmake-targets`：`xmake.lua` 中的目标类型、依赖、源码和参数配置。
- `xmake-packages`：xrepo 依赖、版本、包选项和条件依赖。
- `xmake-toolchains`：MSVC 等工具链选择及 SDK 配置。
- `xmake-project-generator`：Visual Studio 工程、`compile_commands.json` 等生成器。
- `imgui-cpp-development`：Dear ImGui 1.92.x docking、C++ 使用、布局、ID 栈和排障。
- `powershell-safe-invocation`：Windows/PowerShell 7 原生参数、路径、引号和进程调用规范。
- `msvc-cl`：MSVC/clang-cl 参数、CRT、PDB、Windows SDK 和链接问题。
- `cmake`：现代 CMake 目标、依赖、构建目录、工具链和 Preset。

## 安装与维护

- 新 Skill 必须固定上游提交，并通过根目录 `skills-lock.json` 记录来源与内容哈希。
- 只安装当前工作流明确需要的 Skill，不整包导入大量描述，避免增加常驻上下文。
- 安装前审查 `SKILL.md` 及随附脚本；未确认用途的脚本不得执行。
- Skill 按任务匹配自动选择，不在根规则中维护穷举映射；只有实际出现误触发时，再补充最短的必要边界。

## Description 规则

- 描述用户意图，而不是内部实现。
- 保持简短，并尽量和其他 Skill 正交。
- 只有 Skill 被选中后，才加载更深的说明。
- 优先链接 `Docs/` 和 `Tools/`，避免复制大段内容。

## 候选 Skill

- 渲染 pass 调查。
- 着色器绑定验证。
- 场景序列化调试。
- 性能采集与分析。

只有当工作流重复出现、维护收益明确时，再创建 Skill。
