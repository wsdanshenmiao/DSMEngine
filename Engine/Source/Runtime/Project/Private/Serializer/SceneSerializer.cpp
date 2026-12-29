#include "Serializer/Serializer.h"

#include "AssetRegistry.h"
#include "Component/Camera.h"
#include "Component/EntityInfo.h"
#include "Component/Hierarchy.h"
#include "Component/Light.h"
#include "Component/MeshRenderer.h"
#include "Component/Transform.h"
#include "ComponentRegistration.h"
#include "EcsView.h"
#include "GameObject.h"
#include "World.h"

#include <algorithm>
#include <map>
#include <limits>
#include <optional>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace DSM
{
    namespace
    {
        using json = nlohmann::json;

        constexpr std::string_view kTransformKey{"DSM.Transform.Local"};
        constexpr std::string_view kCameraKey{"DSM.Camera"};
        constexpr std::string_view kLightKey{"DSM.Light"};
        constexpr std::string_view kMeshRendererKey{"DSM.MeshRenderer"};

        struct BehaviourDocument
        {
            std::string stableTypeName{};
            bool enabled{true};
        };

        struct ObjectDocument
        {
            std::string name{"GameObject"};
            std::string tag{"Untagged"};
            bool enabled{true};
            ptrdiff_t parent{-1};
            LocalTransformData transform{};
            std::optional<CameraData> camera{};
            std::optional<LightData> light{};
            std::optional<MeshRendererData> meshRenderer{};
            std::vector<BehaviourDocument> behaviours{};
            std::vector<std::pair<ComponentTypeId, std::string>>
                projectComponents{};
        };

        const json* FindComponent(
            const json& components,
            std::initializer_list<std::string_view> keys)
        {
            if(!components.is_object())
            {
                return nullptr;
            }
            for(const std::string_view key : keys)
            {
                const auto found = components.find(std::string{key});
                if(found != components.end() && found->is_object())
                {
                    return &*found;
                }
            }
            return nullptr;
        }

        bool StartsWith(std::string_view text, std::string_view prefix)
        {
            return text.starts_with(prefix);
        }

        std::string_view StripPrefix(
            std::string_view text,
            std::string_view prefix)
        {
            return StartsWith(text, prefix) ? text.substr(prefix.size()) : text;
        }

        LocalTransformData ParseTransform(const json* value)
        {
            LocalTransformData transform{};
            if(value == nullptr)
            {
                return transform;
            }
            if(value->contains("position"))
            {
                transform.position =
                    value->at("position").get<Math::Vector3>();
            }
            if(value->contains("rotation"))
            {
                transform.rotation =
                    value->at("rotation").get<Math::Quaternion>();
            }
            if(value->contains("scale"))
            {
                transform.scale = value->at("scale").get<Math::Vector3>();
            }
            return transform;
        }

        CameraData ParseCamera(const json& value)
        {
            CameraData camera{};
            camera.fovY = value.value("fovY", 0.0f);
            camera.aspectRatio = value.value("aspectRatio", 0.0f);
            camera.nearZ = value.value("nearZ", 0.0f);
            camera.farZ = value.value("farZ", 0.0f);
            camera.reversedZ = value.value("reversedZ", false);
            return camera;
        }

        LightData ParseLight(const json& value)
        {
            LightData light{};
            const int type = value.value("type", 0);
            if(type >= static_cast<int>(LightKind::Directional) &&
                type <= static_cast<int>(LightKind::Spot))
            {
                light.kind = static_cast<LightKind>(type);
            }
            if(value.contains("color"))
            {
                light.color = value.at("color").get<Math::Vector4>();
            }
            if(value.contains("direction"))
            {
                light.direction = value.at("direction").get<Math::Vector3>();
            }
            if(value.contains("position"))
            {
                light.position = value.at("position").get<Math::Vector3>();
            }
            light.range = value.value("range", 0.0f);
            light.innerAngle = value.value("innerAngle", 0.0f);
            light.outerAngle = value.value("outerAngle", 0.0f);
            return light;
        }

        AssetId ResolveMaterialReference(
            const json& value,
            AssetRegistry& assets,
            std::string_view inlineSource,
            size_t index)
        {
            if(value.is_null())
            {
                return {};
            }
            if(value.is_object() &&
                value.contains("source") &&
                value.contains("local"))
            {
                return assets.Find(
                    AssetKind::Material,
                    value.at("source").get<std::string>(),
                    value.at("local").get<std::string>());
            }
            const json& materialJson =
                value.is_object() && value.contains("inline")
                    ? value.at("inline")
                    : value;
            auto material = SerializationDetail::DeserializeMaterial(materialJson);
            if(material == nullptr)
            {
                return {};
            }
            return assets.RegisterMaterial(
                inlineSource,
                "material/" + std::to_string(index),
                material);
        }

        MeshRendererData ParseMeshRenderer(
            const json& value,
            AssetRegistry& assets,
            std::string_view inlineSource)
        {
            MeshRendererData renderer{};
            renderer.renderLayer = value.value("renderLayer", uint32_t{0});
            renderer.castShadow = value.value("castShadow", true);
            renderer.receiveShadow = value.value("receiveShadow", true);
            renderer.enabled = value.value("enabled", true);

            if(value.contains("assetPath"))
            {
                const std::string assetPath =
                    value.at("assetPath").get<std::string>();
                auto model = Model::LoadModel(assetPath);
                if(model == nullptr)
                {
                    throw std::runtime_error(
                        "场景模型不存在或加载失败: " + assetPath);
                }
                const ModelAssetIds ids =
                    assets.RegisterModelAssets(model, assetPath);
                renderer.model = ids.model;

                size_t meshIndex = std::numeric_limits<size_t>::max();
                if(value.contains("meshKey"))
                {
                    const std::string meshKey =
                        value.at("meshKey").get<std::string>();
                    for(size_t index = 0;
                        index < model->meshNodeKeys.size();
                        ++index)
                    {
                        if(model->meshNodeKeys[index] == meshKey)
                        {
                            meshIndex = index;
                            break;
                        }
                    }
                }
                else if(value.contains("meshIndex"))
                {
                    meshIndex = value.at("meshIndex").get<size_t>();
                }
                if(meshIndex >= ids.meshes.size())
                {
                    throw std::runtime_error(
                        "场景模型缺少唯一的网格标识: " + assetPath);
                }
                renderer.mesh = ids.meshes[meshIndex];

                if(value.contains("materials") &&
                    value.at("materials").is_array())
                {
                    for(const auto& materialValue : value.at("materials"))
                    {
                        renderer.materials.push_back(
                            ResolveMaterialReference(
                                materialValue,
                                assets,
                                inlineSource,
                                renderer.materials.size()));
                    }
                }
                else if(meshIndex < model->meshMaterialIndices.size())
                {
                    std::map<uint32_t, uint32_t> localMaterialIndices{};
                    for(const uint32_t modelMaterialIndex :
                        model->meshMaterialIndices[meshIndex])
                    {
                        auto found = localMaterialIndices.find(modelMaterialIndex);
                        uint32_t localIndex = 0;
                        if(found != localMaterialIndices.end())
                        {
                            localIndex = found->second;
                        }
                        else
                        {
                            localIndex =
                                static_cast<uint32_t>(renderer.materials.size());
                            localMaterialIndices.emplace(
                                modelMaterialIndex,
                                localIndex);
                            renderer.materials.push_back(
                                modelMaterialIndex < ids.materials.size()
                                    ? ids.materials[modelMaterialIndex]
                                    : AssetId{});
                        }
                        renderer.materialIndices.push_back(localIndex);
                    }
                }
                if(value.contains("materialIndices") &&
                    value.at("materialIndices").is_array() &&
                    !value.at("materialIndices").empty())
                {
                    renderer.materialIndices.clear();
                    for(const auto& indexValue : value.at("materialIndices"))
                    {
                        renderer.materialIndices.push_back(
                            indexValue.get<uint32_t>());
                    }
                }
                return renderer;
            }

            const json* meshValue = nullptr;
            if(value.contains("inlineMesh"))
            {
                meshValue = &value.at("inlineMesh");
            }
            else if(value.contains("mesh"))
            {
                meshValue = &value.at("mesh");
            }
            if(meshValue != nullptr)
            {
                auto mesh = SerializationDetail::DeserializeMesh(*meshValue);
                if(mesh != nullptr)
                {
                    renderer.mesh = assets.RegisterMesh(
                        inlineSource,
                        "mesh",
                        mesh);
                }
            }
            if(value.contains("materials") &&
                value.at("materials").is_array())
            {
                for(const auto& materialValue : value.at("materials"))
                {
                    renderer.materials.push_back(
                        ResolveMaterialReference(
                            materialValue,
                            assets,
                            inlineSource,
                            renderer.materials.size()));
                }
            }
            if(value.contains("materialIndices") &&
                value.at("materialIndices").is_array())
            {
                for(const auto& indexValue : value.at("materialIndices"))
                {
                    renderer.materialIndices.push_back(
                        indexValue.get<uint32_t>());
                }
            }
            return renderer;
        }

        json SerializeMeshRenderer(
            const MeshRendererData& renderer,
            const AssetRegistry& assets)
        {
            json result = {
                {"renderLayer", renderer.renderLayer},
                {"castShadow", renderer.castShadow},
                {"receiveShadow", renderer.receiveShadow},
                {"enabled", renderer.enabled},
                {"materialIndices", renderer.materialIndices}};

            const std::string modelSource =
                assets.GetSourceKey(renderer.model);
            const std::string meshSource =
                assets.GetSourceKey(renderer.mesh);
            const std::string meshLocal =
                assets.GetLocalKey(renderer.mesh);
            const bool modelBacked =
                !modelSource.empty() &&
                meshSource == modelSource &&
                StartsWith(meshLocal, "mesh:");
            if(modelBacked)
            {
                result["assetPath"] = modelSource;
                result["meshKey"] =
                    std::string{StripPrefix(meshLocal, "mesh:")};
            }
            else if(auto mesh = assets.ResolveMesh(renderer.mesh);
                mesh != nullptr)
            {
                result["inlineMesh"] =
                    SerializationDetail::SerializeMesh(*mesh);
            }

            json materials = json::array();
            for(size_t index = 0; index < renderer.materials.size(); ++index)
            {
                const AssetId materialId = renderer.materials[index];
                const std::string materialSource =
                    assets.GetSourceKey(materialId);
                const std::string materialLocal =
                    assets.GetLocalKey(materialId);
                if(modelBacked &&
                    materialSource == modelSource &&
                    StartsWith(materialLocal, "material:"))
                {
                    materials.push_back({
                        {"source", materialSource},
                        {"local", materialLocal}});
                }
                else if(auto material = assets.ResolveMaterial(materialId);
                    material != nullptr)
                {
                    materials.push_back({
                        {"inline",
                         SerializationDetail::SerializeMaterial(*material)}});
                }
                else
                {
                    materials.push_back(nullptr);
                }
            }
            result["materials"] = std::move(materials);
            return result;
        }

        std::vector<ObjectDocument> ParseDocument(
            const json& sceneJson,
            World world,
            std::string_view scenePath)
        {
            if(!sceneJson.is_object() ||
                !sceneJson.contains("objects") ||
                !sceneJson.at("objects").is_array())
            {
                throw std::runtime_error("场景文档缺少 objects 数组");
            }

            auto& assets = AssetRegistry::Get();
            std::unordered_map<std::string, ComponentTypeId>
                serializableTypes{};
            for(const auto& type :
                GetSerializableComponentTypes(world.GetHandle()))
            {
                serializableTypes.emplace(type.stableName, type.id);
            }
            std::vector<ObjectDocument> documents{};
            documents.reserve(sceneJson.at("objects").size());
            size_t objectIndex = 0;
            for(const auto& objectJson : sceneJson.at("objects"))
            {
                if(!objectJson.is_object())
                {
                    throw std::runtime_error("场景对象必须是 JSON 对象");
                }
                ObjectDocument document{};
                document.name =
                    objectJson.value("name", std::string{"GameObject"});
                document.tag =
                    objectJson.value("tag", std::string{"Untagged"});
                document.enabled = objectJson.value("enabled", true);
                document.parent = objectJson.value("parent", ptrdiff_t{-1});
                if(document.parent < -1 ||
                    document.parent >= static_cast<ptrdiff_t>(documents.size()))
                {
                    throw std::runtime_error(
                        "场景对象的父索引无效: " + document.name);
                }

                const json components = objectJson.contains("components") &&
                        objectJson.at("components").is_object()
                    ? objectJson.at("components")
                    : json::object();
                document.transform = ParseTransform(FindComponent(
                    components,
                    {kTransformKey,
                     "dsm.scene.transform",
                     "class DSM::TransformComponent"}));
                if(const json* camera = FindComponent(
                       components,
                       {kCameraKey,
                        "dsm.scene.camera",
                        "class DSM::CameraComponent"}))
                {
                    document.camera = ParseCamera(*camera);
                }
                if(const json* light = FindComponent(
                       components,
                       {kLightKey,
                        "dsm.scene.light",
                        "class DSM::Light"}))
                {
                    document.light = ParseLight(*light);
                }
                if(const json* renderer = FindComponent(
                       components,
                       {kMeshRendererKey,
                        "dsm.scene.mesh-renderer",
                        "class DSM::MeshRenderer"}))
                {
                    const std::string inlineSource =
                        std::string{scenePath} + "#object/" +
                        std::to_string(objectIndex);
                    document.meshRenderer = ParseMeshRenderer(
                        *renderer,
                        assets,
                        inlineSource);
                }

                std::unordered_set<std::string> seenBehaviourNames{};
                if(objectJson.contains("behaviours") &&
                    objectJson.at("behaviours").is_array())
                {
                    for(const auto& behaviourJson :
                        objectJson.at("behaviours"))
                    {
                        if(!behaviourJson.is_object() ||
                            !behaviourJson.contains("type") ||
                            !behaviourJson.at("type").is_string())
                        {
                            throw std::runtime_error(
                                "Behaviour 条目缺少稳定类型名");
                        }
                        BehaviourDocument behaviour{
                            behaviourJson.at("type").get<std::string>(),
                            behaviourJson.value("enabled", true)};
                        if(behaviour.stableTypeName.empty() ||
                            !seenBehaviourNames
                                 .emplace(behaviour.stableTypeName)
                                 .second ||
                            !world.IsBehaviourRegistered(
                                behaviour.stableTypeName))
                        {
                            throw std::runtime_error(
                                "未知、重复或空的 Behaviour 类型: " +
                                behaviour.stableTypeName);
                        }
                        document.behaviours.push_back(std::move(behaviour));
                    }
                }

                if(const json* nativeScript = FindComponent(
                       components,
                       {"dsm.scene.native-script",
                        "class DSM::NativeScript"}))
                {
                    const std::string scriptType =
                        nativeScript->value("scriptType", std::string{});
                    if(!scriptType.empty())
                    {
                        if(!seenBehaviourNames.emplace(scriptType).second ||
                            !world.IsBehaviourRegistered(scriptType))
                        {
                            throw std::runtime_error(
                                "未知、重复或空的 Behaviour 类型: " +
                                scriptType);
                        }
                        document.behaviours.push_back(BehaviourDocument{
                            scriptType,
                            nativeScript->value("enabled", true)});
                    }
                }

                if(objectJson.contains("projectComponents") &&
                    objectJson.at("projectComponents").is_object())
                {
                    for(const auto& [name, payload] :
                        objectJson.at("projectComponents").items())
                    {
                        const auto type = serializableTypes.find(name);
                        if(type == serializableTypes.end() ||
                            !payload.is_string())
                        {
                            throw std::runtime_error(
                                "未知或无效的项目组件: " + name);
                        }
                        const std::string value =
                            payload.get<std::string>();
                        if(!ValidateComponentValue(
                               world.GetHandle(),
                               type->second,
                               value))
                        {
                            throw std::runtime_error(
                                "项目组件数据无法解析: " + name);
                        }
                        document.projectComponents.emplace_back(
                            type->second,
                            value);
                    }
                }

                documents.push_back(std::move(document));
                ++objectIndex;
            }
            return documents;
        }

        void ApplyDocument(
            World world,
            const std::vector<ObjectDocument>& documents)
        {
            Serializer::ClearWorld(world);
            std::vector<GameObject> objects{};
            objects.reserve(documents.size());
            for(const auto& document : documents)
            {
                GameObject object = world.CreateGameObject(document.name);
                if(!object.IsValid())
                {
                    throw std::runtime_error("World 无法创建场景对象");
                }
                object.SetTag(document.tag);
                object.SetEnabled(document.enabled);
                *object.TryGet<LocalTransformData>() = document.transform;
                if(document.camera)
                {
                    (void)object.SetComponent<CameraData>(*document.camera);
                }
                if(document.light)
                {
                    (void)object.SetComponent<LightData>(*document.light);
                }
                if(document.meshRenderer)
                {
                    (void)object.SetComponent<MeshRendererData>(
                        *document.meshRenderer);
                }
                if(document.parent >= 0)
                {
                    object.SetParent(
                        objects[static_cast<size_t>(document.parent)]);
                }
                for(const auto& behaviour : document.behaviours)
                {
                    if(!world.AddBehaviour(
                           object.GetEntityId(),
                           behaviour.stableTypeName))
                    {
                        throw std::runtime_error(
                            "无法挂接 Behaviour: " +
                            behaviour.stableTypeName);
                    }
                    (void)world.SetBehaviourEnabled(
                        object.GetEntityId(),
                        behaviour.stableTypeName,
                        behaviour.enabled);
                }
                for(const auto& [type, payload] :
                    document.projectComponents)
                {
                    if(!LoadComponentValue(
                           world.GetHandle(),
                           object.GetEntityId(),
                           type,
                           payload))
                    {
                        throw std::runtime_error(
                            "无法恢复项目组件数据");
                    }
                }
                objects.push_back(object);
            }
        }

        json SerializeDocument(
            World world,
            std::string_view scenePath)
        {
            json document = {
                {"schemaVersion", 2},
                {"scenePath", std::string{scenePath}},
                {"objects", json::array()}};
            if(!world.IsValid())
            {
                return document;
            }

            const EcsView ecs{world.GetHandle()};
            const auto& registry = ecs.Registry();
            const auto serializableTypes =
                GetSerializableComponentTypes(world.GetHandle());
            std::vector<entt::entity> roots{};
            for(const auto [raw, hierarchy] :
                registry.view<const Hierarchy>().each())
            {
                if(!hierarchy.parent.IsValid())
                {
                    roots.push_back(raw);
                }
            }
            std::sort(roots.begin(), roots.end());

            auto& assets = AssetRegistry::Get();
            std::queue<std::pair<entt::entity, ptrdiff_t>> queue{};
            for(const entt::entity root : roots)
            {
                queue.push({root, -1});
            }
            while(!queue.empty())
            {
                const auto [raw, parentIndex] = queue.front();
                queue.pop();
                if(!registry.valid(raw))
                {
                    continue;
                }
                const ptrdiff_t currentIndex =
                    static_cast<ptrdiff_t>(document["objects"].size());
                if(const auto* hierarchy = registry.try_get<Hierarchy>(raw))
                {
                    for(const EntityId childId : hierarchy->children)
                    {
                        const entt::entity child =
                            EcsView::ToEnttEntity(childId);
                        if(registry.valid(child))
                        {
                            queue.push({child, currentIndex});
                        }
                    }
                }

                const auto* info = registry.try_get<EntityInfo>(raw);
                const auto* transform =
                    registry.try_get<LocalTransformData>(raw);
                json objectJson = {
                    {"name", info != nullptr
                        ? info->name
                        : std::string{"GameObject"}},
                    {"tag", info != nullptr
                        ? info->tag
                        : std::string{"Untagged"}},
                    {"enabled", info != nullptr ? info->enabled : true},
                    {"parent", parentIndex},
                    {"components", json::object()}};

                if(transform != nullptr)
                {
                    objectJson["components"][std::string{kTransformKey}] = {
                        {"position", transform->position},
                        {"rotation", transform->rotation},
                        {"scale", transform->scale}};
                }
                if(const auto* camera = registry.try_get<CameraData>(raw))
                {
                    objectJson["components"][std::string{kCameraKey}] = {
                        {"fovY", camera->fovY},
                        {"aspectRatio", camera->aspectRatio},
                        {"nearZ", camera->nearZ},
                        {"farZ", camera->farZ},
                        {"reversedZ", camera->reversedZ}};
                }
                if(const auto* light = registry.try_get<LightData>(raw))
                {
                    objectJson["components"][std::string{kLightKey}] = {
                        {"type", static_cast<int>(light->kind)},
                        {"color", light->color},
                        {"direction", light->direction},
                        {"position", light->position},
                        {"range", light->range},
                        {"innerAngle", light->innerAngle},
                        {"outerAngle", light->outerAngle}};
                }
                if(const auto* renderer =
                       registry.try_get<MeshRendererData>(raw))
                {
                    objectJson["components"][std::string{kMeshRendererKey}] =
                        SerializeMeshRenderer(*renderer, assets);
                }

                const EntityId entity = EcsView::FromEnttEntity(raw);
                json projectComponents = json::object();
                for(const auto& type : serializableTypes)
                {
                    std::string payload{};
                    if(SaveComponentValue(
                           world.GetHandle(),
                           entity,
                           type.id,
                           payload))
                    {
                        projectComponents[type.stableName] =
                            std::move(payload);
                    }
                }
                if(!projectComponents.empty())
                {
                    objectJson["projectComponents"] =
                        std::move(projectComponents);
                }

                const auto behaviours = world.GetBehaviours(entity);
                if(!behaviours.empty())
                {
                    auto& array = objectJson["behaviours"] = json::array();
                    for(const auto& behaviour : behaviours)
                    {
                        array.push_back({
                            {"type", behaviour.stableTypeName},
                            {"enabled", behaviour.enabled}});
                    }
                }
                document["objects"].push_back(std::move(objectJson));
            }
            return document;
        }
    }

    bool Serializer::SerializeSceneToFile(
        const std::string& filepath,
        World world,
        std::string_view scenePath)
    {
        try
        {
            const std::string documentPath = scenePath.empty()
                ? filepath
                : std::string{scenePath};
            const json document = SerializeDocument(world, documentPath);
            return SerializeToFile(filepath, document);
        }
        catch(...)
        {
            return false;
        }
    }

    bool Serializer::DeserializeSceneFromFile(
        const std::string& filepath,
        World world)
    {
        try
        {
            if(!world.IsValid())
            {
                return false;
            }
            json document{};
            if(!DeserializeFromFile(filepath, document))
            {
                return false;
            }
            const auto scenePath =
                document.value("scenePath", filepath);
            const auto objects = ParseDocument(document, world, scenePath);
            ApplyDocument(world, objects);
            return true;
        }
        catch(...)
        {
            return false;
        }
    }

    void Serializer::ClearWorld(World world)
    {
        if(!world.IsValid())
        {
            return;
        }
        const EcsView ecs{world.GetHandle()};
        std::vector<EntityId> roots{};
        for(const auto [raw, hierarchy] :
            ecs.Registry().view<const Hierarchy>().each())
        {
            if(!hierarchy.parent.IsValid())
            {
                roots.push_back(EcsView::FromEnttEntity(raw));
            }
        }
        for(const EntityId root : roots)
        {
            world.DestroyEntity(root);
        }
    }
}
