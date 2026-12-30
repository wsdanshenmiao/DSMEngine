# SSAO 半分辨率质量修复

状态：completed

## 摘要 (Summary)

修复当前半分辨率 SSAO 的高频散点、错误自遮挡和硬阈值模糊问题。完成后 SSAO 仍只生成调试图，不参与 Forward/Deferred 最终光照；渲染分辨率继续保持半分辨率。

## 背景 (Context)

当前 SSAO 使用 256×256 逐像素随机噪声、14 个反射样本、半分辨率线性过滤深度以及固定深度阈值的可分离模糊。调试输出中，平坦区域出现大量随机黑点，轮廓附近出现错误遮挡。

相关路径：

- `Engine/Shaders/Common/Passes/SSAO.hlsl`
- `Engine/Shaders/Common/Passes/SSAOBlur.hlsl`
- `Engine/Source/Runtime/Render/Renderer/CommonPass/SSAOPass.h`
- `Engine/Source/Runtime/Render/Renderer/CommonPass/RenderResource.cpp`
- `Engine/Shaders/Common/ResourceData.h`

本期明确不做：

- 不恢复 SSAO 对最终光照的应用。
- 不改成全分辨率 SSAO。
- 不实现 HZB 或深度感知上采样。
- 不改材质 AO 的现有行为。

## 实施计划 (Implementation Plan)

1. 保持 SSAO 输出为 `R32_FLOAT`，避免为 Blur 额外复制半分辨率线性深度。
2. 使用 2×2 点采样选择半分辨率中心深度和法线；同一表面时平均，轮廓处选择最近的线性深度。
3. 将噪声纹理替换为 4×4 确定性旋转纹理，SSAO 使用 16 个固定半球样本和稳定切空间旋转。
4. 所有中心、遮挡和模糊采样改为点采样；Blur 直接读取全分辨率深度并在线性化后计算双边权重。
5. 遮挡累计只统计有效样本，保留半径范围检查和 `depthBias`。
6. 将模糊改为由 `depthSigma`、法线相似度和高斯核组成的平滑双边权重。
7. 保持 AO 合成关闭，更新技术债状态并完成验证记录。

## 验证 (Validation)

从 `E:\Code\DSMEngine` 执行：

```powershell
xmake build RenderLab
.\Tools\CheckShaderIncludes.ps1
git diff --check
```

预期产物和检查：

- C++ 构建成功，Shader 路径检查成功。
- SSAO 调试图中平坦区域无密集随机黑点。
- 墙角保持连续暗部，轮廓不出现大范围黑色光晕。
- Forward/Deferred 最终画面保持当前“不应用 SSAO”的行为。

涉及运行态 Shader 编译和画质的人工入口为：

```powershell
xmake run RenderLab --project Projects\RenderLab\RenderLab.dsmproj
```

本轮不主动操作 GUI；如果无法运行，记录为人工观察未执行。

实际验证记录：

- `dxc -T cs_6_6 -E SSAOCS`：通过，生成 `SSAO.dxil`。
- `dxc -T cs_6_6 -E SSAOBlurCS`：通过，生成 `SSAOBlur.dxil`。
- DXC 反射：`SSAOConstants = 160` 字节，`SSAOBlurConstants = 96` 字节。
- 临时 MSVC 编译检查：`SSAOPass.h` 和 `RenderResource.cpp` 对象编译通过，C++ 常量大小同为 `160` 和 `96`。
- `.\Tools\CheckShaderIncludes.ps1`：通过。
- `git diff --check`：通过。
- `xmake build RenderLab`：被当前分支 Xmake 运行时复制 API 错误阻断，未进入 SSAO 编译。
- CMake RenderLab 构建：被当前分支 ImGui `IMGUI_API` 动态导出宏错误阻断。
- 运行态画质：按用户要求未操作 GUI，未执行截图或人工视角检查。

## 进展 (Progress)

- [x] 读取项目规则和验证协议。
- [x] 确定半分辨率、AO 不参与光照的实施边界。
- [x] 完成 Shader、资源与常量布局修改。
- [x] 完成 DXC、临时 MSVC 和静态验证。
- [x] 整理运行态观察限制和后续事项。

## 意外与发现 (Surprises & Discoveries)

- 当前 SSAO 调试图暴露的主要问题是随机样本与半分辨率线性深度叠加，而不是 AO 合成本身。
- 移除 AO 应用不会保留 RenderGraph 死代码屏障，因为光照 Pass 仍声明读取 SSAO 纹理。
- HLSL 中 `float pad[3]` 的数组对齐曾使初版常量块在 DXC 中变成 196 字节；当前使用具名标量字段和三个独立标量占位，CPU/HLSL 均为 `160` 和 `96` 字节。
- 当前工作区已有的动态链接改动分别使 Xmake 和 CMake 完整构建在 EngineThirdParty 前失败，无法用于本次变更的全量构建结论。

## 决策记录 (Decision Log)

- 半分辨率 AO 保持 `R32_FLOAT`；Blur 直接点采样全分辨率深度并在线性化后使用，避免 `RG32` 的额外存储与读写带宽。
- 继续使用固定世界单位半径和深度偏置，不在本期引入相机距离自适应。
- 噪声使用 4×4 确定性旋转纹理，不引入新的第三方依赖。

## 结果与复盘 (Outcomes & Retrospective)

- SSAO 仍保持半分辨率，并只输出 `R32_FLOAT` AO。
- 中心深度/法线改为 2×2 点采样和轮廓保护选择，遮挡采样全部改为点采样并拒绝越界、背景与无效投影。
- 噪声改为 4×4 确定性旋转纹理，采样核改为 16 个固定半球样本和稳定切空间旋转。
- 模糊改为平滑的深度/法线双边权重，深度由 Blur 直接读取全分辨率深度并按需转换。
- AO 仍未参与 Forward/Deferred 最终光照。
- 剩余风险是运行态参数与视觉调优尚无人工证据；后续进入实际观察时重点检查平坦面散点、轮廓黑晕和相机移动稳定性。
