#include "Renderer/CommonPass/Shadows.h"
#include "Shader/ShaderCache.h"
#include "Material.h"
#include "Mesh.h"
#include "Model.h"
#include "Collision/BoundingSphere.h"
#include "InstrumentorTimer.h"
#include "Shaders/Common/ResourceData.h"
#include "InstrumentorTimer.h"

namespace DSM {
    Shadows::Shadows(GraphicsRenderer &renderer)
        : m_Device(renderer.GetDevice())
    {
        DSM_CORE_ASSERT(sm_Active == nullptr, "Shadows 只允许存在一个实例（阴影图是帧级全局资源）");
        sm_Active = this;
        m_PassCB = m_Device->CreateBuffer(BufferDesc()
            .SetDebugName("Shadow Pass PassConstants Buffer")
            .SetByteSize(sizeof(Math::Matrix4))
            .SetIsConstantBuffer(true)
            .SetIsVolatile(true));

        // 编译 ShadowPass 的着色器
        auto createShader = [&](ShaderType type, const std::string& entryPoint, const auto& define) {
            auto desc = ShaderCompileDesc()
                .SetType(type)
                .SetMode(ShaderMode::SM_6_6)
                .SetEnterPoint(entryPoint)
                .SetFilename("/EngineShaders/Common/Passes/ShadowPass.hlsl");
            if(!std::empty(define)){
                desc.AddDefine(define, "1");
            }
            return renderer.GetShaderCache().GetOrThrow(desc);
        };
        m_ShadowVS = createShader(ShaderType::Vertex, "ShadowPassVS", std::string{});
        m_ShadowVSClip = createShader(ShaderType::Vertex, "ShadowPassVS", "SHADOWS_CLIP");
        m_ShadowPS = createShader(ShaderType::Pixel, "ShadowPassPS", std::string{});
        m_ShadowPSClip = createShader(ShaderType::Pixel, "ShadowPassPS", "SHADOWS_CLIP");

        m_ShadowBindingLayout = m_Device->CreateBindingLayout(BindingLayoutDesc()
            .AddItem(BindingLayoutItem().VolatileConstantBuffer(0))
            .AddItem(BindingLayoutItem().PushConstants(1, sizeof(int) * 2))
            .AddItem(BindingLayoutItem().Sampler(uint32_t(SamplerSlot::AnisoWrap)))
            .AddItem(BindingLayoutItem().StructuredBuffer_SRV(0))
            .AddItem(BindingLayoutItem().StructuredBuffer_SRV(1))
        );

        m_VertexDescs = {
            VertexAttributeDesc()
                .SetName("POSITION")
                .SetFormat(Format::RGB32_FLOAT)
                .SetBufferIndex(0)
                .SetElementStride(sizeof(Math::Vector3)),
            VertexAttributeDesc()
                .SetName("TEXCOORD")
                .SetFormat(Format::RG32_FLOAT)
                .SetBufferIndex(1)
                .SetElementStride(sizeof(Math::Vector2))
        };

    }

    Shadows::~Shadows()
    {
        if (sm_Active == this) sm_Active = nullptr;
    }

    void Shadows::Setup()
    {
        m_ReservedDirectionalLights.clear();
        m_ReservedOtherLights.clear();
        m_OtherLightShadowCount = 0;
    }

    void Shadows::Record(
        GraphicsRenderer& renderer,
        ICommandList& commandList,
        TextureHandle directionalShadowMap,
        TextureHandle otherShadowMap,
        BufferHandle shadowConstants,
        BufferHandle directionalMatrices,
        BufferHandle otherLightShadowData)
    {
        auto& renderRes = RenderResource::GetInstance();
        EnsureShadowTargets(directionalShadowMap, otherShadowMap);

        if(m_CacheMeshBuffer != renderRes.GetMeshBuffer() ||
              m_CacheMaterialBuffer != renderRes.GetMaterialBuffer())
        {
            m_CacheMeshBuffer = renderRes.GetMeshBuffer();
            m_CacheMaterialBuffer = renderRes.GetMaterialBuffer();

            size_t sampleIndex = size_t(SamplerSlot::AnisoWrap);
            m_ShadowBindingSet = m_Device->CreateBindingSet(BindingSetDesc()
                .AddItem(BindingSetItem().ConstantBuffer(0, m_PassCB))
                .AddItem(BindingSetItem().StructuredBuffer_SRV(0, m_CacheMeshBuffer))
                .AddItem(BindingSetItem().StructuredBuffer_SRV(1, m_CacheMaterialBuffer))
                .AddItem(BindingSetItem().Sampler(sampleIndex, renderRes.GetCommonSampler(sampleIndex)))
                , m_ShadowBindingLayout);
        }

        commandList.ClearDepthStencilTexture(
            directionalShadowMap, AllSubresources, true, 1, false, 0);
        commandList.ClearDepthStencilTexture(
            otherShadowMap, AllSubresources, true, 1, false, 0);

        RenderDirectionalShadow(commandList, m_ReservedDirectionalLights, renderer.GetCamera());
        RenderOtherShadow(commandList, m_ReservedOtherLights);

        const auto& dirSetting = sm_Setting.directionalSetting;
        float zRange = m_CameraFrustum.GetFarPlane() - m_CameraFrustum.GetNearPlane();
        Math::Vector3 cascadeRatios = dirSetting.cascadeRatio;
        uint32_t cascadeCount = dirSetting.cascadeCount;

        // 写入阴影变换矩阵
        ShaderResource::ShadowConstants shadowConstantsData{};
        shadowConstantsData.directionalShadowMapSize = Math::Vector2{float(dirSetting.size), 1.f / float(dirSetting.size)};
        shadowConstantsData.otherShadowMapSize = Math::Vector2{float(sm_Setting.otherSetting.size), 1.f / float(sm_Setting.otherSetting.size)};
        shadowConstantsData.recMaxDistance = 1.0f / sm_Setting.distance;
        shadowConstantsData.recDistanceFade = 1.0f / sm_Setting.distanceFade;
        auto cascadeFade = 1 - dirSetting.cascadeFace;
        shadowConstantsData.cascadeFade = 1.f / (1 - cascadeFade * cascadeFade);
        shadowConstantsData.cascadeCount = cascadeCount;
        for(size_t i = 0; i < shadowConstantsData.cascadeCount; ++i) {
            float distance = (i == shadowConstantsData.cascadeCount - 1) ?
                m_CameraFrustum.GetFarPlane() : float(m_CameraFrustum.GetNearPlane() + zRange * cascadeRatios.Get(i));
            shadowConstantsData.cascadeFarPlaneDist.Set(i, distance);
        }

        commandList.WriteBuffer(shadowConstants, &shadowConstantsData, sizeof(ShaderResource::ShadowConstants));
        commandList.WriteBuffer(directionalMatrices,
            m_DirectionalShadowMatrices.data(),
            sizeof(Math::Matrix4) * m_DirectionalShadowMatrices.size());
        commandList.WriteBuffer(otherLightShadowData,
            m_OtherLightShadowData.data(),
            sizeof(ShaderResource::OtherLightShadowData) * m_OtherLightShadowData.size());
    }

    Math::Vector4 Shadows::ReserveDirectionalShadows(const SceneLightInstanceData& light)
    {
        if(m_ReservedDirectionalLights.size() >= sm_MaxShadowedDirectionalLightCount ||
            light.type != LightType::Directional)
        {
            return Math::Vector4{};
        }

        float index = m_ReservedDirectionalLights.size();
        m_ReservedDirectionalLights.push_back(light);
        return Math::Vector4{1, index * sm_Setting.directionalSetting.cascadeCount, 0, 0};
    }

    Math::Vector4 Shadows::ReserveOtherShadows(const SceneLightInstanceData& light)
    {
        const auto lightType = light.type;
        size_t shadowCount = lightType == LightType::Point ? 6 : 1;
        if(m_OtherLightShadowCount + shadowCount > sm_MaxShadowedOtherLightCount ||
            (lightType != LightType::Point && lightType != LightType::Spot))
        {
            return Math::Vector4{};
        }

        m_ReservedOtherLights.push_back(light);
        float index = m_OtherLightShadowCount;
        m_OtherLightShadowCount += shadowCount;
        return Math::Vector4{1, index, lightType == LightType::Point ? 1.f : 0, 0};
    }

    void Shadows::RenderDirectionalShadow(
        ICommandList& commandList,
        std::span<const SceneLightInstanceData> directionalLights,
        const Camera &camera)
    {
        InstrumentationTimer timer("Render Directional Shadows");
        if(directionalLights.empty())
            return;

        auto& renderRes = RenderResource::GetInstance();

        auto bvhRoot = renderRes.GetBVH().GetRoot();
        if(bvhRoot == nullptr)
            return;
        Math::BoundingSphere boundingSphere{bvhRoot->bounds};
        if(boundingSphere.GetRadius() <= 0.f)
            return;

        // 获取相机的视锥体
        m_CameraFrustum = camera.GetFrustum();
        // 变换到世界空间
        m_CameraFrustum *= Math::Matrix4::Inverse(camera.GetViewMatrix());

        auto forwordDir = camera.GetLookAxis();
        auto cameraSphereDir = camera.GetPosition() - boundingSphere.GetCenter();
        auto cameraLen = Math::Vector3::Dot(forwordDir, cameraSphereDir) / forwordDir.Magnitude();
        cameraLen = boundingSphere.GetRadius() - cameraLen;
        if(cameraLen > camera.GetNearZ()){
            cameraLen = std::min(float(cameraLen), camera.GetFarZ());
            m_CameraFrustum.SetFarPlane(cameraLen);
        }

        auto dirLightCount = std::min(directionalLights.size(), sm_MaxShadowedDirectionalLightCount);
        size_t tilesCount = dirLightCount * sm_Setting.directionalSetting.cascadeCount;
        // 拆分为多少块
        size_t split = tilesCount <= 1 ? 1 : (tilesCount <= 4 ? 2 : 4);
        size_t tileSize = sm_Setting.directionalSetting.size / split;
        for(size_t i = 0; i < dirLightCount; ++i){
            RenderDirectionalShadow(
                commandList, boundingSphere, directionalLights[i], i, split, tileSize);
        }
    }

    void Shadows::RenderDirectionalShadow(
        ICommandList& commandList,
        const Math::BoundingSphere &boundingSphere,
        const SceneLightInstanceData& light,
        size_t index, size_t split, size_t tileSize)
    {
        Camera lightCamera{};
        float radius = boundingSphere.GetRadius();
        auto lightPos = -light.direction * 2 * radius;
        Math::Vector4 center{boundingSphere.GetCenter(), 1};
        lightCamera.SetPosition(Math::Vector3{center} + lightPos);
        lightCamera.LookAt(Math::Vector3{center}, {0,1,0});

        auto lightView = lightCamera.GetViewMatrix();
        center = center * lightView;

        size_t cascadeCount = sm_Setting.directionalSetting.cascadeCount;
        size_t tileOffset = index * cascadeCount;
        Math::Vector3 ratios = sm_Setting.directionalSetting.cascadeRatio;

        // 平行光包围盒无限大，所有 CastShadow 物体在每个 cascade 均可见
        // 预收集一次，避免每个 cascade 重复遍历 BVH
        auto& renderRes = RenderResource::GetInstance();
        std::vector<GameObject> visibleObjects;
        for(const auto& obj : renderRes.GetNoBoundsObjects()){
            const auto* renderObject = renderRes.FindRenderObject(obj);
            if(renderObject != nullptr && renderObject->castShadow){
                visibleObjects.push_back(obj);
            }
        }
        for(const auto& [obj, node] : renderRes.GetBVH().GetLeafNodes()){
            (void)obj;
            const auto* renderObject = renderRes.FindRenderObject(node->object);
            if(renderObject != nullptr && renderObject->castShadow){
                visibleObjects.push_back(node->object);
            }
        }

        for(size_t cascadeIndex = 0; cascadeIndex < cascadeCount; ++cascadeIndex){
            // 计算级联的视锥体
            auto cascadeFrustum = m_CameraFrustum;
            float zRange = cascadeFrustum.GetFarPlane() - cascadeFrustum.GetNearPlane();
            float nearPlane = cascadeFrustum.GetNearPlane();
            if(cascadeIndex > 1){
                nearPlane = cascadeFrustum.GetNearPlane() + zRange * ratios.Get(cascadeIndex - 2);
            }
            float farPlane = cascadeFrustum.GetFarPlane();
            if(cascadeIndex != cascadeCount - 1){
                farPlane = cascadeFrustum.GetNearPlane() + zRange * ratios.Get(cascadeIndex);
            }

            cascadeFrustum.SetNearPlane(nearPlane);
            cascadeFrustum.SetFarPlane(farPlane);

            // 将视锥体变换到光照空间
            cascadeFrustum *= lightView;
            auto frustumCorners = cascadeFrustum.GetCorners();
            Math::AxisAlignedBox cameraBounds{std::span{frustumCorners}};
            Math::Vector3 lightCameraMin = cameraBounds.GetMin();
            Math::Vector3 lightCameraMax = cameraBounds.GetMax();

            // 将正交矩阵与 ShadowMap 的纹素进行对齐
            Math::Vector3 worldUnitsPerTexelVec = (lightCameraMax - lightCameraMin) / float(tileSize);
            lightCameraMin /= worldUnitsPerTexelVec;
            lightCameraMin = Math::Vector3::Floor(lightCameraMin);
            lightCameraMin *= worldUnitsPerTexelVec;

            lightCameraMax /= worldUnitsPerTexelVec;
            lightCameraMax = Math::Vector3::Floor(lightCameraMax);
            lightCameraMax *= worldUnitsPerTexelVec;

            size_t tileIndex = tileOffset + cascadeIndex;

            // 获取正交投影
            float l = std::max(center.Get(0) - radius, lightCameraMin.Get(0));
            float b = std::max(center.Get(1) - radius, lightCameraMin.Get(1));
            float n = std::max(center.Get(2) - radius, lightCameraMin.Get(2));
            float r = std::min(center.Get(0) + radius, lightCameraMax.Get(0));
            float t = std::min(center.Get(1) + radius, lightCameraMax.Get(1));
            float f = std::min(center.Get(2) + radius, lightCameraMax.Get(2));
            Math::Matrix4 proj = Math::GetOrthographicMatrix(l, r, b, t, n, f);

            auto viewProj = Math::Matrix4::Transpose(lightView * proj);
            Math::Vector2 offset{float(tileIndex % split), float(tileIndex / split)};
            m_DirectionalShadowMatrices[tileIndex] = ConvertToAtlasMatrix(viewProj, offset, 1.f / split);

            DrawShadowObjects(commandList, m_DirectionalShadowFB, viewProj,
                GetTileViewport(tileIndex, split, tileSize), true, std::span{visibleObjects});
        }
    }

    void Shadows::RenderOtherShadow(
        ICommandList& commandList,
        std::span<const SceneLightInstanceData> otherLights)
    {
        InstrumentationTimer timer("Render Other Shadows");

        size_t shadowedLightCount = 0;
        for(size_t lightIndex = 0; lightIndex < otherLights.size(); ++lightIndex){
            const auto& light = otherLights[lightIndex];
            const size_t currShadowCount = (light.type == LightType::Point) ? 6 : 1;
            if(shadowedLightCount >= sm_MaxShadowedOtherLightCount){
                break;
            }
            else if(shadowedLightCount + currShadowCount > sm_MaxShadowedOtherLightCount){
                continue;
            }

            auto lightTimerName = std::string("Render Shadow for Light ") + std::to_string(lightIndex);
            InstrumentationTimer lightTimer(lightTimerName.c_str());
            switch (light.type) {
                case LightType::Point:
                    RenderPointLightShadow(commandList, light, shadowedLightCount);
                    shadowedLightCount += 6;
                    break;
                case LightType::Spot:
                    RenderSpotLightShadow(commandList, light, shadowedLightCount);
                    ++shadowedLightCount;
                    break;
                default:
                    break;
            }
        }
    }

    void Shadows::RenderPointLightShadow(
        ICommandList& commandList,
        const SceneLightInstanceData& light,
        size_t index)
    {
        Camera lightCamera{};
        lightCamera.SetPosition(light.position);

        size_t split = m_OtherLightShadowCount <= 1 ? 1 : (m_OtherLightShadowCount <= 4 ? 2 : 4);
        const size_t atlasSize = sm_Setting.otherSetting.size;
        const size_t tileSize = atlasSize / split;

        const float range = std::max(light.range, 1e-3f);
        const float nearZ = std::max(0.001f, range * 0.0001f);
        const float farZ = std::max(range, nearZ + 1e-3f);
        const float filterSize = 2.f / tileSize;
		const float fov = std::atanf(1 + filterSize) * 2;
        lightCamera.SetFrustum(fov, 1.0f, nearZ, farZ);

        for(size_t face = 0; face < 6; ++face){
            auto faceDir = GetCubeMapFaceDirection(face);
            Math::Vector3 up;
            switch(face) {
                case 0: // +X
                case 1: up = Math::Vector3{0, 1, 0}; break; // -X
                case 2: up = Math::Vector3{0, 0, -1}; break; // +Y
                case 3: up = Math::Vector3{0, 0, 1}; break; // -Y
                case 4: // +Z
                case 5: // -Z
                default: up = Math::Vector3{0, 1, 0}; break;
            }
            lightCamera.LookTo(faceDir, up);

            auto viewProj = Math::Matrix4::Transpose(lightCamera.GetViewProjMatrix());
            const size_t tileIndex = index + face;
            Math::Vector2 offset{float(tileIndex % split), float(tileIndex / split)};
            m_OtherLightShadowData[tileIndex] = GetOtherLightShadowData(
                ConvertToAtlasMatrix(viewProj, offset, 1.f / split),
                offset, 1.f / split, 1.f / atlasSize * 0.5f);
            DrawModelShadow(
                commandList,
                m_OtherShadowFB,
                viewProj,
                GetTileViewport(tileIndex, split, tileSize),
                false,
                light.bounds);
        }
    }

    void Shadows::RenderSpotLightShadow(
        ICommandList& commandList,
        const SceneLightInstanceData& light,
        size_t index)
    {
        Camera lightCamera{};
        lightCamera.SetPosition(light.position);

        const float range = std::max(light.range, 1e-3f);
        const float nearZ = std::max(0.001f, range * 0.0001f);
        const float farZ = std::max(range, nearZ + 1e-3f);
        const float minFov = std::numbers::pi_v<float> / 180.0f;
        const float maxFov = std::numbers::pi_v<float> - 1e-3f;
        const float fovY = std::clamp(light.outerAngle * 2.0f, minFov, maxFov);
        lightCamera.SetFrustum(fovY, 1.0f, nearZ, farZ);

        auto up = Math::Vector3{0, 1, 0};
        if(std::abs(Math::Vector3::Dot(light.direction, up)) > 0.999f){
            up = Math::Vector3{0, 0, 1};
        }
        lightCamera.LookTo(light.direction, up);
        auto viewProj = Math::Matrix4::Transpose(lightCamera.GetViewProjMatrix());

        // 计算瓦片数据
        size_t split = m_OtherLightShadowCount <= 1 ? 1 : (m_OtherLightShadowCount <= 4 ? 2 : 4);
        const size_t atlasSize = sm_Setting.otherSetting.size;
        const size_t tileSize = atlasSize / split;

        Math::Vector2 offset{float(index % split), float(index / split)};
        m_OtherLightShadowData[index] = GetOtherLightShadowData(
            ConvertToAtlasMatrix(viewProj, offset, 1.f / split),
            offset, 1.f / split, 1.f / atlasSize * 0.5f);
        DrawModelShadow(
            commandList,
            m_OtherShadowFB,
            viewProj,
            GetTileViewport(index, split, tileSize),
            false,
            light.bounds);
    }

    void Shadows::DrawModelShadow(
        ICommandList& commandList,
        IFramebuffer* framebuffer,
        const Math::Matrix4 &viewProj,
        Viewport viewport,
        bool isDirectionalLightShadow,
        const Math::AxisAlignedBox& lightBounds)
    {
        auto& renderRes = RenderResource::GetInstance();

        // 收集可见物体
        std::vector<GameObject> visibleObjects;

        for(const auto& obj : renderRes.GetNoBoundsObjects()){
            const auto* renderObject = renderRes.FindRenderObject(obj);
            if(renderObject != nullptr && renderObject->castShadow){
                visibleObjects.push_back(obj);
            }
        }

        // BVH 遍历 — 用裸指针避免 shared_ptr 引用计数开销
        std::stack<Math::BVHTree::BVHNode*> nodeStack;
        nodeStack.push(renderRes.GetBVH().GetRoot().get());
        while(!nodeStack.empty()){
            auto node = nodeStack.top();
            nodeStack.pop();

            if(node == nullptr)
                continue;

            if(node->left == nullptr && node->right == nullptr){
                const auto* renderObject = renderRes.FindRenderObject(node->object);
                if(renderObject != nullptr && renderObject->castShadow){
                    visibleObjects.push_back(node->object);
                }
            }
            else{
                if(node->left != nullptr && node->left->bounds.Intersects(lightBounds)){
                    nodeStack.push(node->left.get());
                }
                if(node->right != nullptr && node->right->bounds.Intersects(lightBounds)){
                    nodeStack.push(node->right.get());
                }
            }
        }

        DrawShadowObjects(
            commandList,
            framebuffer,
            viewProj,
            viewport,
            isDirectionalLightShadow,
            std::span{visibleObjects});
    }

    void Shadows::DrawShadowObjects(
        ICommandList& commandList,
        IFramebuffer* framebuffer,
        const Math::Matrix4 &viewProj,
        Viewport viewport,
        bool isDirectionalLightShadow,
        std::span<const GameObject> objects)
    {
        auto& renderRes = RenderResource::GetInstance();
        commandList.WriteBuffer(m_PassCB, &viewProj, sizeof(Math::Matrix4));

        auto state = GraphicsState{}
            .AddBindingSet(m_ShadowBindingSet, 0)
            .SetFramebuffer(framebuffer)
            .SetViewport(ViewportState().AddViewportAndScissorRect(viewport));

        const auto& filterMode = isDirectionalLightShadow ?
            sm_Setting.directionalSetting.filter : sm_Setting.otherSetting.filter;

        for(const auto& obj : objects){
            if(!obj.GetHandle().IsValid())
                continue;
            const auto* renderObject = renderRes.FindRenderObject(obj);
            if(renderObject == nullptr || !renderObject->castShadow)
                continue;

            const auto mesh = renderObject->mesh;
            if(mesh == nullptr)
                continue;

            state.vertexBuffers.resize(0);
            if(auto slot = Mesh::VertexAttributeSlot::Position; mesh->HasVertexAttribute(slot)){
                state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));
            }
            if(auto slot = Mesh::VertexAttributeSlot::UV; mesh->HasVertexAttribute(slot)){
                state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));
            }
            for(size_t subMeshIndex = 0; subMeshIndex < mesh->GetSubMeshCount(); ++subMeshIndex){
                const auto material =
                    subMeshIndex < renderObject->subMeshMaterials.size()
                        ? renderObject->subMeshMaterials[subMeshIndex]
                        : nullptr;
                if(material == nullptr)
                    continue;

                const bool needsAlphaClip =
                    material->IsTransparent() || material->IsAlphaMasked();
                // clip 与非 clip 阴影管线根签名不同，不能把上一种材质的 bindless 表留到下一次 draw。
                state.bindings.resize(needsAlphaClip ? 2 : 1);
                size_t option = ShadowOption::None;
                if(needsAlphaClip){
                    option |= ShadowOption::AlphaClip;
                }
                if(!isDirectionalLightShadow){
                    option |= ShadowOption::EnableDepthClip;
                }
                state.SetPipeline(GetShadowPipeline(option, filterMode))
                    .SetIndexBuffer(mesh->GetIndexBufferBinding(subMeshIndex));
                if(needsAlphaClip){
                    state.AddBindingSet(renderRes.GetTextureBindlessTable(), 1);
                }

                commandList.SetGraphicsState(state);

                // objectIndex 索引 MeshData，materialIndex 索引 MaterialData，
                // 两者在 GPU 缓冲里是独立的数组，不能混用
                const int pushConstants[2] = {
                    int(renderRes.GetObjectIndex().at(obj)),
                    int(renderRes.GetObjectMaterialIndex().at(obj)[subMeshIndex])
                };
                commandList.SetPushConstants(pushConstants, sizeof(pushConstants));

                commandList.DrawIndexed(DrawArguments()
                    .SetVertexCount(mesh->GetIndexCount(subMeshIndex))
                    .SetStartIndexLocation(mesh->GetIndexOffset(subMeshIndex))
                    .SetStartVertexLocation(mesh->GetVertexOffset(subMeshIndex)));
            }
        }

    }

    Viewport Shadows::GetTileViewport(size_t index, size_t split, size_t tileSize) const
    {
        size_t x = (index % split) * tileSize;
        size_t y = (index / split) * tileSize;
        return Viewport(x, x + tileSize, y, y + tileSize, 0, 1);
    }

    Math::Matrix4 Shadows::ConvertToAtlasMatrix(const Math::Matrix4 &m, Math::Vector2 offset, float scale) const
    {
        // 进行纹理坐标的转换后变换到对应 Tile
        Math::Matrix4 atlasTransform{
            Math::Vector4{scale * 0.5f, 0.f, 0.f, (offset.Get(0) + 0.5f) * scale},
            Math::Vector4{0.f, scale * -0.5f, 0.f, (offset.Get(1) + 0.5f) * scale},
            Math::Vector4{0.f, 0.f, 1.f, 0.f},
            Math::Vector4{0.f, 0.f, 0.f, 1.f}
        };

        return atlasTransform * m;
    }

    void Shadows::EnsureShadowTargets(
        TextureHandle directionalShadowMap,
        TextureHandle otherShadowMap)
    {
        if (m_CachedDirectionalShadowMap != directionalShadowMap) {
            // 同一逻辑 ShadowMap 会随 frame slot 切换物理对象，每个对象保留自己的 FB。
            auto& framebuffer = m_DirectionalShadowFramebuffers[directionalShadowMap.Get()];
            if (framebuffer == nullptr) {
                framebuffer = m_Device->CreateFramebuffer(
                    FramebufferDesc().SetDepthAttachment(directionalShadowMap));
            }
            m_DirectionalShadowFB = framebuffer;
            m_CachedDirectionalShadowMap = directionalShadowMap;
        }
        if (m_CachedOtherShadowMap != otherShadowMap) {
            // 其他光源阴影图使用独立缓存，避免和方向光缓存互相驱逐。
            auto& framebuffer = m_OtherShadowFramebuffers[otherShadowMap.Get()];
            if (framebuffer == nullptr) {
                framebuffer = m_Device->CreateFramebuffer(
                    FramebufferDesc().SetDepthAttachment(otherShadowMap));
            }
            m_OtherShadowFB = framebuffer;
            m_CachedOtherShadowMap = otherShadowMap;
        }
        if (m_ShadowPipeline[0] == nullptr && m_DirectionalShadowFB != nullptr) {
            CreateShadowPipelines(m_DirectionalShadowFB);
        }
    }

    void Shadows::CreateShadowPipelines(IFramebuffer* framebuffer)
    {
        auto createPipeline = [&](IShader* vsHandle, IShader* psHandle, const auto& renderState) {
            auto pipelineDesc = GraphicsPipelineDesc()
                .SetVertexShader(vsHandle)
                .SetInputLayout(m_Device->CreateInputLayout(m_VertexDescs, vsHandle))
                .SetRenderState(renderState)
                .AddBindingLayout(m_ShadowBindingLayout, 0);
            if (psHandle != nullptr) {
                pipelineDesc.SetPixelShader(psHandle)
                    .AddBindingLayout(RenderResource::GetInstance().GetTextureBindlessLayout(), 1);
            }
            return m_Device->CreateGraphicsPipeline(pipelineDesc, framebuffer);
        };

        const size_t filterModeCount = size_t(ShadowSetting::FilterMode::Count);
        for (size_t i = 0; i < m_ShadowPipeline.size(); ++i) {
            const ShadowOption option = ShadowOption(i / filterModeCount);
            const bool clip = HasFlags(option, ShadowOption::AlphaClip);
            const bool enableDepthClip = HasFlags(option, ShadowOption::EnableDepthClip);
            auto renderState = RenderState{};
            const float scale = (i % filterModeCount) + 1;
            renderState.rasterState
                .SetSlopeScaleDepthBias(1.5f * scale)
                .SetDepthBias(100 * scale)
                .SetDepthClipEnable(enableDepthClip);
            m_ShadowPipeline[i] = createPipeline(
                clip ? m_ShadowVSClip : m_ShadowVS,
                clip ? m_ShadowPSClip : nullptr,
                renderState);
        }
    }

    size_t Shadows::GetCubeMapFaceIndex(const Math::Vector3 &direction) const
    {
        Math::Vector3 absDir = Math::Vector3::Abs(direction);
        size_t faceIndex = 0;
        if(absDir.Get(0) > absDir.Get(1) && absDir.Get(0) > absDir.Get(2)){
            faceIndex = (direction.Get(0) > 0.f) ? 0 : 1; // +X : -X
        }
        else if(absDir.Get(1) > absDir.Get(0) && absDir.Get(1) > absDir.Get(2)){
            faceIndex = (direction.Get(1) > 0.f) ? 2 : 3; // +Y : -Y
        }
        else{
            faceIndex = (direction.Get(2) > 0.f) ? 4 : 5; // +Z : -Z
        }
        return faceIndex;
    }

    Math::Vector3 Shadows::GetCubeMapFaceDirection(size_t faceIndex) const
    {
        switch(faceIndex)
        {
        case 0: return Math::Vector3{1.f, 0.f, 0.f}; // +X
        case 1: return Math::Vector3{-1.f, 0.f, 0.f}; // -X
        case 2: return Math::Vector3{0.f, 1.f, 0.f}; // +Y
        case 3: return Math::Vector3{0.f, -1.f, 0.f}; // -Y
        case 4: return Math::Vector3{0.f, 0.f, 1.f}; // +Z
        case 5: return Math::Vector3{0.f, 0.f, -1.f}; // -Z
        default: return Math::Vector3();
        }
    }

    ShaderResource::OtherLightShadowData Shadows::GetOtherLightShadowData(
        Math::Matrix4 viewProj,
        const Math::Vector2 &offset,
        float scale,
        float border) const
    {
        ShaderResource::OtherLightShadowData data;
        data.shadowMatrix = std::move(viewProj);
        data.shadowParams = Math::Vector4{
            offset.Get(0) * scale + border,
            offset.Get(1) * scale + border,
            scale - 2 * border,
            0};
        return data;
    }
}
