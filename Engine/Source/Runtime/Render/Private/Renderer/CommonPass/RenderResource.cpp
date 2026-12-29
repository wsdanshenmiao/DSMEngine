#include "Renderer/CommonPass/RenderResource.h"

#include "AssetRegistry.h"
#include "Component/Camera.h"
#include "Component/Light.h"
#include "Component/MeshRenderer.h"
#include "Component/Transform.h"
#include "EcsView.h"
#include "Material.h"
#include "Mesh.h"
#include "Shaders/Common/ResourceData.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <ranges>
#include <stack>

namespace DSM
{
    namespace
    {
        Math::AxisAlignedBox ComputeLightBounds(const LightData& light)
        {
            constexpr float kEpsilon = 1e-6f;
            const float safeRange = std::max(0.0f, light.range);
            switch(light.kind)
            {
            case LightKind::Directional:
                return Math::AxisAlignedBox{
                    Math::Vector3{std::numeric_limits<float>::lowest()},
                    Math::Vector3{std::numeric_limits<float>::max()}};
            case LightKind::Point:
            {
                const Math::Vector3 extents{safeRange, safeRange, safeRange};
                return Math::AxisAlignedBox{
                    light.position - extents,
                    light.position + extents};
            }
            case LightKind::Spot:
            {
                if(safeRange <= kEpsilon)
                {
                    return Math::AxisAlignedBox{light.position, light.position};
                }
                const Math::Vector3 direction = light.direction.NearZero()
                    ? Math::Vector3{0.0f, -1.0f, 0.0f}
                    : light.direction.Normalized();
                const float maxHalfAngle =
                    std::numbers::pi_v<float> * 0.5f - 1e-4f;
                const float halfAngle =
                    std::clamp(light.outerAngle, 0.0f, maxHalfAngle);
                const float radius = safeRange * std::tan(halfAngle);
                const Math::Vector3 baseCenter =
                    light.position + direction * safeRange;
                const auto axisExtent = [&](int axis)
                {
                    const float directionAxis = direction.Get(axis);
                    const float radial = radius * std::sqrt(
                        std::max(0.0f, 1.0f - directionAxis * directionAxis));
                    const float apex = light.position.Get(axis);
                    const float base = baseCenter.Get(axis);
                    return Math::Vector2{
                        std::min(apex, base - radial),
                        std::max(apex, base + radial)};
                };
                const auto x = axisExtent(0);
                const auto y = axisExtent(1);
                const auto z = axisExtent(2);
                return Math::AxisAlignedBox{
                    Math::Vector3{x.Get(0), y.Get(0), z.Get(0)},
                    Math::Vector3{x.Get(1), y.Get(1), z.Get(1)}};
            }
            }
            return {};
        }

        void BuildRenderWorldData(
            EcsView ecs,
            AssetRegistry& assets,
            RenderWorldData& output)
        {
            output.meshes.clear();
            output.lights.clear();
            output.cameras.clear();

            ecs.Each<const WorldTransformData, const MeshRendererData>(
                [&](entt::entity raw, const WorldTransformData& transform,
                    const MeshRendererData& renderer)
                {
                    const EntityId entity = EcsView::FromEnttEntity(raw);
                    if(!renderer.enabled || !ecs.IsActiveInHierarchy(entity))
                    {
                        return;
                    }
                    Mesh* mesh = assets.TryGetMesh(renderer.mesh);
                    if(mesh == nullptr)
                    {
                        return;
                    }
                    RenderMeshInstance instance{};
                    instance.entity = entity;
                    instance.mesh = renderer.mesh;
                    instance.materials = renderer.materials;
                    instance.materialIndices = renderer.materialIndices;
                    instance.worldMatrix = transform.matrix;
                    instance.worldBounds = mesh->bounds * transform.matrix;
                    instance.renderLayer = renderer.renderLayer;
                    instance.castShadow = renderer.castShadow;
                    instance.receiveShadow = renderer.receiveShadow;
                    output.meshes.push_back(std::move(instance));
                });

            ecs.Each<const LightData>(
                [&](entt::entity raw, const LightData& light)
                {
                    const EntityId entity = EcsView::FromEnttEntity(raw);
                    if(!ecs.IsActiveInHierarchy(entity))
                    {
                        return;
                    }
                    output.lights.push_back(RenderLightInstance{
                        entity,
                        light.kind,
                        light.color,
                        light.direction,
                        light.position,
                        light.range,
                        light.innerAngle,
                        light.outerAngle,
                        ComputeLightBounds(light)});
                });

            ecs.Each<const WorldTransformData, const CameraData>(
                [&](entt::entity raw, const WorldTransformData& transform,
                    const CameraData& camera)
                {
                    const EntityId entity = EcsView::FromEnttEntity(raw);
                    if(!ecs.IsActiveInHierarchy(entity))
                    {
                        return;
                    }
                    output.cameras.push_back(
                        RenderCameraInstance{entity, transform.matrix, camera});
                });
        }
    }

    RenderResource& RenderResource::GetInstance()
    {
        static RenderResource instance;
        return instance;
    }

    void RenderResource::Create(IDevice* device)
    {
        DSM_ASSERT(device != nullptr);
        if(GetInstance().m_Device != nullptr)
        {
            return;
        }

        GetInstance().m_Device = device;

        auto bindlessDesc = BindlessLayoutDesc()
            .SetVisibility(ShaderType::Pixel)
            .SetFirstSlot(0)
            .AddRegisterSpace(BindingLayoutItem::Texture_SRV(1));
        GetInstance().m_TextureBindlessLayout =
            device->CreateBindlessLayout(bindlessDesc);
        GetInstance().m_TextureBindlessTable =
            device->CreateDescriptorTable(GetInstance().m_TextureBindlessLayout);
        GetInstance().CreateSamplers(device);
    }

    void RenderResource::Destroy()
    {
        auto& renderRes = GetInstance();
        renderRes.m_Device = nullptr;
        renderRes.m_CommonSamplers.fill(nullptr);
        renderRes.m_BVH.Clear();

        renderRes.m_OpaqueObjects.clear();
        renderRes.m_TransparentObjects.clear();
        renderRes.m_ObjInFrustum.clear();
        renderRes.m_NoBoundsObjects.clear();
        renderRes.m_ObjectIndex.clear();
        renderRes.m_LastFrameObjectIndex.clear();
        renderRes.m_ObjectMaterialIndex.clear();
        renderRes.m_RenderObjects.clear();
        renderRes.m_RenderObjectIndex.clear();

        renderRes.m_MeshBuffer = nullptr;
        renderRes.m_LastFrameMeshBuffer = nullptr;
        renderRes.m_MaterialBuffer = nullptr;
        renderRes.m_Textures.clear();

        renderRes.m_MeshData.clear();
        renderRes.m_MaterialData.clear();
        renderRes.m_RenderWorldData = {};
        renderRes.m_MaterialMap.clear();
        renderRes.m_DefaultMaterial.reset();
        renderRes.m_AliveObjects.clear();
        renderRes.m_NodesToErase.clear();
        renderRes.m_ActiveWorldValue = 0;

        renderRes.m_TextureBindlessLayout = nullptr;
        renderRes.m_TextureBindlessTable = nullptr;
    }

    void RenderResource::UpdateRenderResource(
        const Camera& camera,
        WorldHandle world)
    {
        m_LastFrameObjectIndex.swap(m_ObjectIndex);
        m_ObjectIndex.clear();
        m_ObjInFrustum.clear();
        m_OpaqueObjects.clear();
        m_TransparentObjects.clear();
        m_ObjectMaterialIndex.clear();
        m_RenderObjects.clear();
        m_RenderObjectIndex.clear();
        m_NoBoundsObjects.clear();
        m_AliveObjects.clear();
        m_NodesToErase.clear();
        m_RenderWorldData.Clear();

        if(!world.IsValid() || m_Device == nullptr)
        {
            m_BVH.Clear();
            m_ActiveWorldValue = 0;
            return;
        }

        if(m_ActiveWorldValue != world.value || m_ExtractionEpoch == 0)
        {
            m_ActiveWorldValue = world.value;
            ++m_ExtractionEpoch;
        }

        auto& assets = AssetRegistry::Get();
        const EcsView ecs{world};
        BuildRenderWorldData(ecs, assets, m_RenderWorldData);

        auto& meshDataArr = m_MeshData;
        auto& matDataArr = m_MaterialData;
        auto& matMap = m_MaterialMap;
        meshDataArr.clear();
        matDataArr.clear();
        matMap.clear();
        if(m_TextureBindlessTable == nullptr)
        {
            return;
        }
        const size_t objectCount = m_RenderWorldData.meshes.size();
        meshDataArr.reserve(objectCount);
        matDataArr.reserve(objectCount);
        m_RenderObjects.reserve(objectCount);
        m_RenderObjectIndex.reserve(objectCount);
        m_AliveObjects.reserve(objectCount);

        for(const auto& instance : m_RenderWorldData.meshes)
        {
            Mesh* mesh = assets.TryGetMesh(instance.mesh);
            if(mesh == nullptr)
            {
                continue;
            }

            RenderObject renderObject{};
            renderObject.entity = instance.entity;
            renderObject.mesh = mesh;
            renderObject.castShadow = instance.castShadow;

            const size_t objectIndex =
                std::size(m_OpaqueObjects) + std::size(m_TransparentObjects);

            const auto bounds = instance.worldBounds;
            if(bounds.IsValid())
            {
                m_AliveObjects.insert(instance.entity);
                m_BVH.InsertOrUpdateNode(instance.entity, bounds);
            }
            else
            {
                m_ObjInFrustum.push_back(instance.entity);
                m_NoBoundsObjects.push_back(instance.entity);
            }

            ShaderResource::MeshData meshData{};
            meshData.world = Math::Matrix4::Transpose(instance.worldMatrix);
            meshData.worldIT = Math::Matrix4::Inverse(meshData.world);
            meshDataArr.push_back(std::move(meshData));

            bool isTransparent = false;
            for(size_t subMeshIndex = 0;
                subMeshIndex < mesh->GetSubMeshCount();
                ++subMeshIndex)
            {
                const size_t materialIndex =
                    subMeshIndex < instance.materialIndices.size()
                        ? instance.materialIndices[subMeshIndex]
                        : 0;
                Material* material = materialIndex < instance.materials.size()
                    ? assets.TryGetMaterial(instance.materials[materialIndex])
                    : nullptr;
                if(material == nullptr)
                {
                    if(m_DefaultMaterial == nullptr)
                    {
                        m_DefaultMaterial = std::make_shared<Material>(
                            Shader::Find("/EngineShaders/ForwardShader/LitPass.hlsl"));
                    }
                    material = m_DefaultMaterial.get();
                }

                if(auto found = matMap.find(material); found != matMap.end())
                {
                    m_ObjectMaterialIndex[instance.entity].push_back(found->second);
                }
                else
                {
                    matMap[material] = matMap.size();
                    m_ObjectMaterialIndex[instance.entity].push_back(matMap[material]);

                    ShaderResource::MaterialData materialData{};
                    materialData.baseColor = material->GetBaseColor();
                    materialData.emissiveColor = material->GetEmissiveColor();
                    materialData.normalTexScale = material->GetNormalTexScale();
                    materialData.metallicFactor = material->GetMetallicFactor();
                    materialData.roughnessFactor = material->GetRoughnessFactor();
                    materialData.alphaCutoff = material->GetAlphaCutoff();
                    materialData.alphaMode = static_cast<int>(material->GetAlphaMode());

                    for(const auto& [index, texture] :
                        material->GetTextures() | std::views::enumerate)
                    {
                        if(auto textureSize = std::size(m_Textures);
                            !m_Textures.contains(texture))
                        {
                            m_Textures[texture] = textureSize;
                            if(m_TextureBindlessTable->GetCapacity() <
                                std::size(m_Textures))
                            {
                                m_Device->ResizeDescriptorTable(
                                    m_TextureBindlessTable,
                                    std::max(textureSize * 2, size_t{1}));
                            }
                            m_Device->WriteDescriptorTable(
                                m_TextureBindlessTable,
                                BindingSetItem::Texture_SRV(textureSize, texture));
                        }
                        materialData.textureIndex[index] = m_Textures[texture];
                    }
                    matDataArr.push_back(materialData);
                }

                renderObject.subMeshMaterials.push_back(material);
                isTransparent |= material->IsTransparent();
            }
            renderObject.transparent = isTransparent;

            m_RenderObjectIndex[instance.entity] = m_RenderObjects.size();
            m_RenderObjects.push_back(std::move(renderObject));
            m_ObjectIndex[instance.entity] = objectIndex;
            auto& objects = isTransparent
                ? m_TransparentObjects
                : m_OpaqueObjects;
            objects.push_back(instance.entity);
        }

        for(const auto& [entity, node] : m_BVH.GetLeafNodes())
        {
            (void)entity;
            if(!m_AliveObjects.contains(node->entity))
            {
                m_NodesToErase.push_back(node);
            }
        }
        for(const auto& node : m_NodesToErase)
        {
            m_BVH.RemoveNode(node);
        }

        Math::Frustum cameraFrustum = camera.GetFrustum();
        cameraFrustum *= Math::Matrix4::Inverse(camera.GetViewMatrix());
        std::stack<std::shared_ptr<Math::BVHTree::BVHNode>> stack{};
        stack.push(m_BVH.GetRoot());
        while(!std::empty(stack))
        {
            auto node = stack.top();
            stack.pop();
            if(node == nullptr)
            {
                continue;
            }
            if(cameraFrustum.Intersects(node->bounds))
            {
                if(node->entity.IsValid())
                {
                    m_ObjInFrustum.push_back(node->entity);
                }
                if(node->left != nullptr)
                {
                    stack.push(node->left);
                }
                if(node->right != nullptr)
                {
                    stack.push(node->right);
                }
            }
        }

        const auto resizeBuffer = [this]<typename T>(
            BufferHandle& buffer,
            const std::vector<T>& dataArr)
        {
            const auto bufferSize =
                sizeof(T) * std::max(dataArr.size(), size_t{1});
            const bool isNull = buffer == nullptr;
            if(isNull || bufferSize > buffer->GetDesc().byteSize)
            {
                buffer = m_Device->CreateBuffer(BufferDesc()
                    .SetByteSize(isNull
                        ? bufferSize
                        : std::max(bufferSize, buffer->GetDesc().byteSize * 2))
                    .SetStructStride(sizeof(T))
                    .SetDebugName(typeid(T).name()));
            }
        };
        resizeBuffer(m_MeshBuffer, meshDataArr);
        resizeBuffer(m_MaterialBuffer, matDataArr);

        auto cmdList = m_Device->CreateCommandList(
            CommandListParameters().SetDebugName("Update Render Resource"));
        cmdList->Open();

        if(m_MeshBuffer != nullptr)
        {
            const auto meshBufferSize = m_MeshBuffer->GetDesc().byteSize;
            if(m_LastFrameMeshBuffer == nullptr ||
                m_LastFrameMeshBuffer->GetDesc().byteSize < meshBufferSize)
            {
                m_LastFrameMeshBuffer = m_Device->CreateBuffer(BufferDesc{}
                    .SetByteSize(meshBufferSize)
                    .SetStructStride(sizeof(ShaderResource::MeshData))
                    .SetDebugName("Last Frame Mesh Buffer"));
            }
            if(!meshDataArr.empty())
            {
                cmdList->CopyBuffer(
                    m_LastFrameMeshBuffer,
                    0,
                    m_MeshBuffer,
                    0,
                    meshBufferSize);
            }
        }
        if(!meshDataArr.empty())
        {
            cmdList->WriteBuffer(
                m_MeshBuffer,
                meshDataArr.data(),
                meshDataArr.size() * sizeof(ShaderResource::MeshData));
        }
        if(!matDataArr.empty())
        {
            cmdList->WriteBuffer(
                m_MaterialBuffer,
                matDataArr.data(),
                matDataArr.size() * sizeof(ShaderResource::MaterialData));
        }
        cmdList->Close();
        m_Device->ExecuteCommandList(cmdList);
    }

    const RenderResource::RenderObject* RenderResource::FindRenderObject(
        EntityId entity) const noexcept
    {
        const auto found = m_RenderObjectIndex.find(entity);
        return found != m_RenderObjectIndex.end() &&
                found->second < m_RenderObjects.size()
            ? &m_RenderObjects[found->second]
            : nullptr;
    }

    void RenderResource::CreateSamplers(IDevice* device)
    {
        auto& samplers = m_CommonSamplers;
        samplers[uint8_t(SamplerSlot::PointClamp)] =
            device->CreateSampler(SamplerDesc()
                .SetAllAddressModes(SamplerAddressMode::Clamp)
                .SetAllFilters(false));
        samplers[uint8_t(SamplerSlot::LinearClamp)] =
            device->CreateSampler(SamplerDesc()
                .SetAllAddressModes(SamplerAddressMode::Clamp)
                .SetAllFilters(true));
        samplers[uint8_t(SamplerSlot::AnisoClamp)] =
            device->CreateSampler(SamplerDesc()
                .SetAllAddressModes(SamplerAddressMode::Clamp)
                .SetMaxAnisotropy(4));
        samplers[uint8_t(SamplerSlot::PointWrap)] =
            device->CreateSampler(SamplerDesc()
                .SetAllAddressModes(SamplerAddressMode::Wrap)
                .SetAllFilters(false));
        samplers[uint8_t(SamplerSlot::LinearWrap)] =
            device->CreateSampler(SamplerDesc()
                .SetAllAddressModes(SamplerAddressMode::Wrap)
                .SetAllFilters(true));
        samplers[uint8_t(SamplerSlot::AnisoWrap)] =
            device->CreateSampler(SamplerDesc()
                .SetAllAddressModes(SamplerAddressMode::Wrap)
                .SetMaxAnisotropy(4));
        samplers[uint8_t(SamplerSlot::PointBorder)] =
            device->CreateSampler(SamplerDesc()
                .SetAllAddressModes(SamplerAddressMode::Border)
                .SetAllFilters(false));
        samplers[uint8_t(SamplerSlot::LinearBorder)] =
            device->CreateSampler(SamplerDesc()
                .SetAllAddressModes(SamplerAddressMode::Border)
                .SetAllFilters(true));
        samplers[uint8_t(SamplerSlot::Shadow)] =
            device->CreateSampler(SamplerDesc()
                .SetAllAddressModes(SamplerAddressMode::Border)
                .SetAllFilters(false)
                .SetComparisonFunc(ComparisonFunc::LessOrEqual)
                .SetReductionType(SamplerReductionType::Comparison));
    }
}
