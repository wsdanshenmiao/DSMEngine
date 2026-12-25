#include "Component/ComponentFacade.h"
#include "Component/ComponentRegistry.h"
#include "Component/MeshRenderer.h"
#include "Component/MeshRendererImpl.h"
#include "Object/GameObjectImpl.h"

#include <utility>

namespace DSM
{
    bool MeshRenderer::IsValid() const noexcept
    {
        return ResolveComponentFacade<MeshRendererImpl>(
            m_Handle) != nullptr;
    }

    bool MeshRenderer::IsEnabled() const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->IsEnabled();
        }
        return false;
    }

    bool MeshRenderer::CastShadow() const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->CastShadow();
        }
        return false;
    }

    bool MeshRenderer::ReceiveShadow() const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->ReceiveShadow();
        }
        return false;
    }

    uint32_t MeshRenderer::GetRenderLayer() const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->GetRenderLayer();
        }
        return 0;
    }

    Math::AxisAlignedBox MeshRenderer::GetLocalBounds() const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->GetLocalBounds();
        }
        return {};
    }

    Math::AxisAlignedBox MeshRenderer::GetWorldBounds() const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->GetBounds();
        }
        return {};
    }

    std::shared_ptr<Mesh> MeshRenderer::GetMesh() const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->GetMesh();
        }
        return {};
    }

    std::shared_ptr<Model> MeshRenderer::GetModel() const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->GetModel();
        }
        return {};
    }

    size_t MeshRenderer::GetMaterialCount() const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->GetMaterials().size();
        }
        return 0;
    }

    std::shared_ptr<Material> MeshRenderer::GetMaterial(size_t index) const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->GetMaterial(index);
        }
        return {};
    }

    size_t MeshRenderer::GetMaterialIndex(size_t subMeshIndex) const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->GetMaterialIndex(subMeshIndex);
        }
        return 0;
    }

    size_t MeshRenderer::GetMaterialIndexOrDefault(size_t subMeshIndex) const noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            return component->GetMaterialIndexOrDefault(subMeshIndex);
        }
        return 0;
    }

    void MeshRenderer::SetEnabled(bool enabled) noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            component->SetEnabled(enabled);
        }
    }

    void MeshRenderer::SetCastShadow(bool castShadow) noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            component->SetCastShadow(castShadow);
        }
    }

    void MeshRenderer::SetReceiveShadow(bool receiveShadow) noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            component->SetReceiveShadow(receiveShadow);
        }
    }

    void MeshRenderer::SetRenderLayer(uint32_t layer) noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            component->SetRenderLayer(layer);
        }
    }

    void MeshRenderer::SetLocalBounds(Math::AxisAlignedBox bounds) noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            component->SetLocalBounds(bounds);
        }
    }

    void MeshRenderer::SetMesh(std::shared_ptr<Mesh> mesh) noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            component->SetMesh(mesh);
        }
    }

    void MeshRenderer::SetModel(std::shared_ptr<Model> model) noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            component->SetModel(model);
        }
    }

    void MeshRenderer::SetMaterials(std::vector<std::shared_ptr<Material>> materials) noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            component->SetMaterials(std::move(materials));
        }
    }

    void MeshRenderer::SetMaterial(
        size_t index,
        std::shared_ptr<Material> material) noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            component->SetMaterial(index, material);
        }
    }

    void MeshRenderer::SetMaterialIndex(
        size_t subMeshIndex,
        size_t materialIndex) noexcept
    {
        if (auto component = ResolveComponentFacade<MeshRendererImpl>(
                m_Handle)) {
            component->SetMaterialIndex(subMeshIndex, materialIndex);
        }
    }

    namespace
    {
        const IComponent* GetMeshRenderer(const GameObjectImpl& object) noexcept
        {
            return object.GetComponent<MeshRendererImpl>();
        }

        bool AddMeshRenderer(GameObjectImpl& object)
        {
            if (!object.HasComponent<MeshRendererImpl>()) {
                object.AddComponent<MeshRendererImpl>();
            }
            return object.HasComponent<MeshRendererImpl>();
        }

        bool RemoveMeshRenderer(GameObjectImpl& object) noexcept
        {
            return object.RemoveComponent<MeshRendererImpl>();
        }

        void CopyMeshRenderer(GameObjectImpl& destination, const GameObjectImpl& source)
        {
            auto* sourceComponent = source.GetComponent<MeshRendererImpl>();
            auto* destinationComponent = destination.GetComponent<MeshRendererImpl>();
            if (sourceComponent == nullptr || destinationComponent == nullptr) {
                return;
            }
            destinationComponent->SetRenderLayer(sourceComponent->GetRenderLayer());
            destinationComponent->SetCastShadow(sourceComponent->CastShadow());
            destinationComponent->SetReceiveShadow(sourceComponent->ReceiveShadow());
            destinationComponent->SetEnabled(sourceComponent->IsEnabled());
            destinationComponent->SetMaterials(sourceComponent->GetMaterials());
            if (const auto& mesh = sourceComponent->GetMesh(); mesh != nullptr) {
                destinationComponent->SetMesh(mesh);
                for (size_t index = 0; index < mesh->GetSubMeshCount(); ++index) {
                    destinationComponent->SetMaterialIndex(
                        index, sourceComponent->GetMaterialIndexOrDefault(index));
                }
            }
            destinationComponent->SetModel(sourceComponent->GetModel());
            destinationComponent->SetLocalBounds(sourceComponent->GetLocalBounds());
        }
    }

    const ComponentOperations& GetMeshRendererComponentOperations() noexcept
    {
        static constexpr ComponentOperations operations{
            MeshRenderer::TypeId,
            &GetMeshRenderer,
            &AddMeshRenderer,
            &RemoveMeshRenderer,
            &CopyMeshRenderer
        };
        return operations;
    }
}
