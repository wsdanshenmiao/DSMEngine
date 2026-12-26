# Engine/Tools 规则

- 工具链由 CMake、C++ `DSMTool` 和 Python 3 标准库 CLI 组成；不要重新引入 PowerShell 业务实现或包装脚本。
- C++ Host 工具只承担模块图、staging、manifest、schema 和强类型校验；Python CLI 只负责参数、进程和日志编排，不复制 staging/manifest/schema 业务规则。
- `DSMTool` 只依赖 C++ 标准库与仓库 `nlohmann/json`，不得链接 Runtime、Editor、D3D12 或 EnTT。
- Python CLI 从仓库根目录执行时使用 `pathlib`/`subprocess` 参数列表；输入路径必须解析并校验边界，退出码保持 `0` 成功、非零失败。
- 可能产生大量输出的工具应将完整日志写入 `.tmp/verification/`，终端只返回退出码、关键诊断和产物路径。
- `dsm.py verify` 的脚本退出码约定为 `0` 通过、`1` 验证失败、`2` 前置条件阻塞；`status.raw.json` 记录实际命令退出码。
- 递归删除、移动或覆盖前必须验证绝对目标位于预期输出目录；不清理与当前任务无关的构建或用户产物。
- 修改 C++ Host 工具后运行 `DSMTool self-test`；修改 Python CLI 后运行 `python -m unittest discover -s Engine/Tools/dsm/tests -v`。
- 不在日志中记录凭据或其他敏感值；未经任务明确要求不增加网络副作用。
