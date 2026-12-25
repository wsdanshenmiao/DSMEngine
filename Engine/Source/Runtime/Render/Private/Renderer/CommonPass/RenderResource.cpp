#include "Renderer/CommonPass/RenderResource.h"
#include "Shaders/Common/ResourceData.h"
#include "Material.h"
#include "Mesh.h"
#include "Scene.h"

#include <ranges>

namespace DSM{
    RenderResource& RenderResource::GetInstance()
    {
        static RenderResource instance;
        return instance;
    }

    void RenderResource::Create(IDevice *device)
    {
        DSM_ASSERT(device != nullptr);
        if(GetInstance().m_Device != nullptr)
            return;

        GetInstance().m_Device = device;

        // 创建纹理 Bindless 描述符布局
        auto bindlessDesc = BindlessLayoutDesc()
            .SetVisibility(ShaderType::Pixel)
            .SetFirstSlot(0)
            .AddRegisterSpace(BindingLayoutItem::Texture_SRV(1));
        GetInstance().m_TextureBindlessLayout = device->CreateBindlessLayout(bindlessDesc);
        // 创建纹理 Bindless 描述符表
        GetInstance().m_TextureBindlessTable = device->CreateDescriptorTable(GetInstance().m_TextureBindlessLayout);

		GetInstance().CreateSamplers(device);
    }

    void RenderResource::Destroy()
    {
        auto& renderRes = GetInstance();

        renderRes.m_Device = nullptr;
        renderRes.m_CommonSamplers.fill(nullptr);

        renderRes.m_BVH = {};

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
        renderRes.m_SceneSnapshot.meshes.clear();
        renderRes.m_SceneSnapshot.lights.clear();
        renderRes.m_MaterialMap.clear();
        renderRes.m_AliveObjects.clear();
        renderRes.m_NodesToErase.clear();

        renderRes.m_TextureBindlessLayout = nullptr;
        renderRes.m_TextureBindlessTable = nullptr;
    }

    void RenderResource::UpdateRenderResource(const Camera& camera)
    {
        // swap 而不是赋值：把上一帧索引表整体转交给 lastFrame，避免每帧复制
        // 381 项的 unordered_map；随后 m_ObjectIndex 复用旧 lastFrame 的桶内存。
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

        const Scene scene = GetActiveScene();
        if (!scene.IsValid()) {
            m_BVH = {};
            return;
        }

        // 不再按值复制整张 BVH 叶子表。改为记录本帧「有有效包围盒」的存活物体，
        // 帧末遍历真实叶子表做差集，收集待删节点后统一删除。
        auto& meshDataArr = m_MeshData;
        auto& matDataArr = m_MaterialData;
        auto& matMap = m_MaterialMap;
        meshDataArr.clear();
        matDataArr.clear();
        matMap.clear();
        BuildSceneRenderSnapshot(scene, m_SceneSnapshot);
        const size_t objectCount = m_SceneSnapshot.meshes.size();
        meshDataArr.reserve(objectCount);
        matDataArr.reserve(objectCount);
        m_RenderObjects.reserve(objectCount);
        m_RenderObjectIndex.reserve(objectCount);
        m_AliveObjects.reserve(objectCount);
        for (const auto& instance : m_SceneSnapshot.meshes) {
            const GameObject object = instance.object;
            const auto mesh = instance.mesh;
            if (mesh == nullptr)
                continue;

            RenderObject renderObject{};
            renderObject.object = object;
            renderObject.mesh = mesh;
            renderObject.castShadow = instance.castShadow;

            auto objIndex = std::size(m_OpaqueObjects) + std::size(m_TransparentObjects);

            // 仅有效世界盒进入 BVH，其余对象由无包围盒路径处理
            const auto bounds = instance.worldBounds;
            if (bounds.IsValid()) {
                m_AliveObjects.insert(object);
                m_BVH.InsertOrUpdateNode(object, bounds);
            }
            else {
                m_ObjInFrustum.push_back(object);
                m_NoBoundsObjects.push_back(object);
            }

            ShaderResource::MeshData meshData{};
            meshData.world = Math::Matrix4::Transpose(instance.worldMatrix);
            meshData.worldIT = Math::Matrix4::Inverse(meshData.world);
            meshDataArr.push_back(std::move(meshData));

            bool isTransparent = false;
            for(size_t subMeshIndex = 0; subMeshIndex < mesh->GetSubMeshCount(); ++subMeshIndex){
                const size_t matIndex = subMeshIndex < instance.materialIndices.size()
                    ? instance.materialIndices[subMeshIndex]
                    : 0;
                auto material = matIndex < instance.materials.size()
                    ? instance.materials[matIndex] : nullptr;
                if(material == nullptr){
                    material = std::make_shared<Material>(Shader::Find("/EngineShaders/ForwardShader/LitPass.hlsl"));
                    MeshRenderer meshRenderer = object.GetComponent<MeshRenderer>();
                    meshRenderer.SetMaterial(matIndex, material);
                }

                // 如果材质已经存在，直接使用已有的材质索引，否则创建新的材质数据并分配新的材质索引
                if(auto it = matMap.find(material); it != std::end(matMap)){
                    m_ObjectMaterialIndex[object].push_back(it->second);
                }
                else{
                    matMap[material] = matMap.size();
                    m_ObjectMaterialIndex[object].push_back(matMap[material]);

                    ShaderResource::MaterialData matData{};
                    matData.baseColor = material->GetBaseColor();
                    matData.emissiveColor = material->GetEmissiveColor();
                    matData.normalTexScale = material->GetNormalTexScale();
                    matData.metallicFactor = material->GetMetallicFactor();
                    matData.roughnessFactor = material->GetRoughnessFactor();
                    matData.alphaCutoff = material->GetAlphaCutoff();
                    matData.alphaMode = static_cast<int>(material->GetAlphaMode());

                    for (const auto& [index, tex] : material->GetTextures() | std::views::enumerate) {
                        if (auto texSize = std::size(m_Textures); !m_Textures.contains(tex)) {
                            m_Textures[tex] = texSize;
                            if (m_TextureBindlessTable->GetCapacity() < std::size(m_Textures)) {
                                // 扩大描述符表的大小
                                m_Device->ResizeDescriptorTable(m_TextureBindlessTable, std::max(texSize * 2, 1zu));
                            }
                            m_Device->WriteDescriptorTable(m_TextureBindlessTable, BindingSetItem::Texture_SRV(texSize, tex));
                        }
                        matData.textureIndex[index] = m_Textures[tex];
                    }
                    matDataArr.push_back(matData);
                }

                renderObject.subMeshMaterials.push_back(material);
                isTransparent |= material->IsTransparent();
            }
            renderObject.transparent = isTransparent;

            m_RenderObjectIndex[object] = m_RenderObjects.size();
            m_RenderObjects.push_back(std::move(renderObject));
            m_ObjectIndex[object] = objIndex;
            auto& objects = isTransparent ? m_TransparentObjects : m_OpaqueObjects;
            objects.push_back(object);
        }

        // 移除不在本帧存活集合中的叶子节点。
        // 先收集再删除，避免在遍历 m_LeafNodes 时修改它。
        for (const auto& [objectHandle, node] : m_BVH.GetLeafNodes()) {
            (void)objectHandle;
            if (!m_AliveObjects.contains(node->object)) {
                m_NodesToErase.push_back(node);
            }
        }
        for (const auto& node : m_NodesToErase) {
            m_BVH.RemoveNode(node);
        }

        Math::Frustum cameraFrustum = camera.GetFrustum();
        cameraFrustum *= Math::Matrix4::Inverse(camera.GetViewMatrix());
        std::stack<std::shared_ptr<Math::BVHTree::BVHNode>> stack{};
        stack.push(m_BVH.GetRoot());
        while (!std::empty(stack)) {
            auto node = stack.top();
            stack.pop();
            if(node == nullptr)
                continue;

            if (cameraFrustum.Intersects(node->bounds)) {
                if (node->object.GetHandle().IsValid()) {
                    m_ObjInFrustum.push_back(node->object);
                }
                if(node->left != nullptr)
                    stack.push(node->left);
                if(node->right != nullptr)
                    stack.push(node->right);
            }
        }

        // 为所有的物体生成 MeshBuffer 和 MaterialBuffer
        auto resizeBuffer = [this] <typename T> (BufferHandle& buffer, const std::vector<T>& dataArr) {
            auto bufferSize = sizeof(T) * std::max(dataArr.size(), size_t{1});
            bool isNull = buffer == nullptr;
            if(isNull || bufferSize > buffer->GetDesc().byteSize){
                buffer = m_Device->CreateBuffer(BufferDesc()
                    .SetByteSize(isNull ? bufferSize : std::max(bufferSize, buffer->GetDesc().byteSize * 2))
                    .SetStructStride(sizeof(T))
                    .SetDebugName(typeid(T).name()));
            }
        };
        resizeBuffer(m_MeshBuffer, meshDataArr);
        resizeBuffer(m_MaterialBuffer, matDataArr);

        auto cmdList = m_Device->CreateCommandList(CommandListParameters().SetDebugName("Update Render Resource"));
        cmdList->Open();

        if(m_MeshBuffer != nullptr){
            auto meshBufferSize = m_MeshBuffer->GetDesc().byteSize;
            if(m_LastFrameMeshBuffer == nullptr || m_LastFrameMeshBuffer->GetDesc().byteSize < meshBufferSize){
                m_LastFrameMeshBuffer = m_Device->CreateBuffer(BufferDesc{}
                    .SetByteSize(meshBufferSize)
                    .SetStructStride(sizeof(ShaderResource::MeshData))
                    .SetDebugName("Last Frame Mesh Buffer"));
            }
            if (!meshDataArr.empty())
                cmdList->CopyBuffer(m_LastFrameMeshBuffer, 0, m_MeshBuffer, 0, meshBufferSize);
        }
        if (!meshDataArr.empty())
            cmdList->WriteBuffer(m_MeshBuffer, meshDataArr.data(), meshDataArr.size() * sizeof(ShaderResource::MeshData));
        if (!matDataArr.empty())
            cmdList->WriteBuffer(m_MaterialBuffer, matDataArr.data(), matDataArr.size() * sizeof(ShaderResource::MaterialData));
        cmdList->Close();
        m_Device->ExecuteCommandList(cmdList);
    }

    const RenderResource::RenderObject* RenderResource::FindRenderObject(
        GameObject object) const noexcept
    {
        const auto found = m_RenderObjectIndex.find(object);
        return found != m_RenderObjectIndex.end() &&
            found->second < m_RenderObjects.size()
            ? &m_RenderObjects[found->second]
            : nullptr;
    }

    void RenderResource::CreateSamplers(IDevice* device)
    {
        auto& samplers = m_CommonSamplers;

        samplers[uint8_t(SamplerSlot::PointClamp)] = device->CreateSampler(SamplerDesc()
            .SetAllAddressModes(SamplerAddressMode::Clamp)
            .SetAllFilters(false));
        samplers[uint8_t(SamplerSlot::LinearClamp)] = device->CreateSampler(SamplerDesc()
            .SetAllAddressModes(SamplerAddressMode::Clamp)
            .SetAllFilters(true));
        samplers[uint8_t(SamplerSlot::AnisoClamp)] = device->CreateSampler(SamplerDesc()
            .SetAllAddressModes(SamplerAddressMode::Clamp)
            .SetMaxAnisotropy(4));
        samplers[uint8_t(SamplerSlot::PointWrap)] = device->CreateSampler(SamplerDesc()
            .SetAllAddressModes(SamplerAddressMode::Wrap)
            .SetAllFilters(false));
        samplers[uint8_t(SamplerSlot::LinearWrap)] = device->CreateSampler(SamplerDesc()
            .SetAllAddressModes(SamplerAddressMode::Wrap)
            .SetAllFilters(true));
        samplers[uint8_t(SamplerSlot::AnisoWrap)] = device->CreateSampler(SamplerDesc()
            .SetAllAddressModes(SamplerAddressMode::Wrap)
            .SetMaxAnisotropy(4));
        samplers[uint8_t(SamplerSlot::PointBorder)] = device->CreateSampler(SamplerDesc()
            .SetAllAddressModes(SamplerAddressMode::Border)
            .SetAllFilters(false));
        samplers[uint8_t(SamplerSlot::LinearBorder)] = device->CreateSampler(SamplerDesc()
            .SetAllAddressModes(SamplerAddressMode::Border)
            .SetAllFilters(true));
        samplers[uint8_t(SamplerSlot::Shadow)] = device->CreateSampler(SamplerDesc()
            .SetAllAddressModes(SamplerAddressMode::Border)
            .SetAllFilters(false)   // 点采样
            .SetComparisonFunc(ComparisonFunc::LessOrEqual)
            .SetReductionType(SamplerReductionType::Comparison));
    }

}
