#include "Serializer/Serializer.h"

#include "ComponentSchemaAccess.h"
#include "EcsView.h"
#include "GameObject.h"
#include "World.h"

#include <algorithm>
#include <cstdint>
#include <queue>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace DSM
{
    namespace
    {
        using json = nlohmann::json;
        using Schema = ComponentRegistration::ComponentSchemaDescriptor;

        struct BehaviourDocument
        {
            std::string stableTypeName{};
            bool enabled{true};
        };

        struct ComponentDocument
        {
            ComponentTypeId id{};
            std::string ownerModuleId{};
            std::string localName{};
            SerializationValue value{};
        };

        struct ObjectDocument
        {
            std::string name{"GameObject"};
            std::string tag{"Untagged"};
            bool enabled{true};
            std::ptrdiff_t parent{-1};
            std::vector<ComponentDocument> components{};
            std::vector<BehaviourDocument> behaviours{};
        };

        json ToJson(const SerializationValue& value)
        {
            if(value.IsNull())
            {
                return nullptr;
            }
            if(value.IsBoolean())
            {
                return value.AsBoolean();
            }
            if(value.IsInteger())
            {
                if(const auto* unsignedValue = std::get_if<std::uint64_t>(
                       &value.StorageValue()))
                {
                    return *unsignedValue;
                }
                return value.AsInteger();
            }
            if(value.IsNumber())
            {
                return value.AsNumber();
            }
            if(value.IsString())
            {
                return value.AsString();
            }
            if(value.IsArray())
            {
                json array = json::array();
                for(const auto& element : value.AsArray())
                {
                    array.push_back(ToJson(element));
                }
                return array;
            }
            json object = json::object();
            for(const auto& [name, fieldValue] : value.AsObject())
            {
                object[name] = ToJson(fieldValue);
            }
            return object;
        }

        SerializationValue FromJson(const json& value)
        {
            if(value.is_null())
            {
                return SerializationValue::Null();
            }
            if(value.is_boolean())
            {
                return SerializationValue::Boolean(value.get<bool>());
            }
            if(value.is_number_unsigned())
            {
                return SerializationValue::Unsigned(value.get<std::uint64_t>());
            }
            if(value.is_number_integer())
            {
                return SerializationValue::Integer(value.get<std::int64_t>());
            }
            if(value.is_number_float())
            {
                return SerializationValue::Floating(value.get<double>());
            }
            if(value.is_string())
            {
                return SerializationValue::String(value.get<std::string>());
            }
            if(value.is_array())
            {
                SerializationValue::Array array{};
                array.reserve(value.size());
                for(const auto& element : value)
                {
                    array.push_back(FromJson(element));
                }
                return SerializationValue::ArrayValue(std::move(array));
            }
            if(value.is_object())
            {
                SerializationValue::Object object{};
                for(const auto& [name, fieldValue] : value.items())
                {
                    object.emplace_back(name, FromJson(fieldValue));
                }
                return SerializationValue::ObjectValue(std::move(object));
            }
            throw std::runtime_error("场景组件包含不支持的 JSON 值");
        }

        const Schema* FindSchema(
            std::span<const Schema> schemas,
            std::string_view ownerModuleId,
            std::string_view localName) noexcept
        {
            const auto found = std::ranges::find_if(
                schemas,
                [&](const Schema& schema)
                {
                    return schema.ownerModuleId == ownerModuleId &&
                        schema.localName == localName;
                });
            return found != schemas.end() ? &*found : nullptr;
        }

        std::vector<ObjectDocument> ParseDocument(
            const json& sceneJson,
            World world,
            std::string_view)
        {
            if(!sceneJson.is_object() ||
                sceneJson.value("schemaVersion", 0) != 3 ||
                !sceneJson.contains("objects") ||
                !sceneJson.at("objects").is_array())
            {
                throw std::runtime_error("场景文档必须是 schemaVersion=3 并包含 objects");
            }

            const auto schemas = GetComponentSchemas(world.GetHandle());
            std::vector<ObjectDocument> documents{};
            documents.reserve(sceneJson.at("objects").size());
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
                document.parent =
                    objectJson.value("parent", std::ptrdiff_t{-1});
                if(document.parent < -1 ||
                    document.parent >=
                        static_cast<std::ptrdiff_t>(documents.size()))
                {
                    throw std::runtime_error(
                        "场景对象的父索引无效: " + document.name);
                }

                std::unordered_set<std::string> seenComponents{};
                if(objectJson.contains("components"))
                {
                    if(!objectJson.at("components").is_array())
                    {
                        throw std::runtime_error("components 必须是数组");
                    }
                    for(const auto& componentJson :
                        objectJson.at("components"))
                    {
                        if(!componentJson.is_object() ||
                            !componentJson.contains("type") ||
                            !componentJson.at("type").is_object() ||
                            !componentJson.at("type").contains("ownerModuleId") ||
                            !componentJson.at("type").contains("localName") ||
                            !componentJson.contains("fields"))
                        {
                            throw std::runtime_error("组件条目缺少 type/fields");
                        }
                        const std::string owner =
                            componentJson.at("type")
                                .at("ownerModuleId")
                                .get<std::string>();
                        const std::string local =
                            componentJson.at("type")
                                .at("localName")
                                .get<std::string>();
                        const Schema* schema =
                            FindSchema(schemas, owner, local);
                        if(schema == nullptr || !schema->persistent)
                        {
                            throw std::runtime_error(
                                "未知组件: " + owner + "/" + local);
                        }
                        if(!seenComponents.emplace(
                               owner + '\x1f' + local).second)
                        {
                            throw std::runtime_error(
                                "同一对象包含重复组件: " + owner + "/" + local);
                        }
                        SerializationValue value =
                            FromJson(componentJson.at("fields"));
                        if(!ValidateComponentValue(
                               world.GetHandle(),
                               schema->id,
                               value))
                        {
                            throw std::runtime_error(
                                "组件字段无法解析: " + owner + "/" + local);
                        }
                        document.components.push_back(ComponentDocument{
                            schema->id,
                            owner,
                            local,
                            std::move(value)});
                    }
                }

                std::unordered_set<std::string> seenBehaviourNames{};
                if(objectJson.contains("behaviours"))
                {
                    if(!objectJson.at("behaviours").is_array())
                    {
                        throw std::runtime_error("behaviours 必须是数组");
                    }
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

                documents.push_back(std::move(document));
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
            for(const ObjectDocument& document : documents)
            {
                GameObject object = world.CreateGameObject(document.name);
                if(!object.IsValid())
                {
                    throw std::runtime_error("World 无法创建场景对象");
                }
                object.SetTag(document.tag);
                for(const ComponentDocument& component : document.components)
                {
                    if(!LoadComponentValue(
                           world.GetHandle(),
                           object.GetEntityId(),
                           component.id,
                           component.value,
                           true))
                    {
                        throw std::runtime_error(
                            "无法恢复组件: " + component.ownerModuleId +
                            "/" + component.localName);
                    }
                }
                object.SetEnabled(document.enabled);
                if(document.parent >= 0)
                {
                    object.SetParent(
                        objects[static_cast<std::size_t>(document.parent)]);
                }
                for(const BehaviourDocument& behaviour : document.behaviours)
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
                objects.push_back(object);
            }
        }

        json SerializeDocument(World world, std::string_view scenePath)
        {
            json document = {
                {"schemaVersion", 3},
                {"scenePath", std::string{scenePath}},
                {"objects", json::array()}};
            if(!world.IsValid())
            {
                return document;
            }

            const EcsView ecs{world.GetHandle()};
            const auto& registry = ecs.Registry();
            const auto schemas = GetComponentSchemas(world.GetHandle());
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

            std::queue<std::pair<entt::entity, std::ptrdiff_t>> queue{};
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
                const std::ptrdiff_t currentIndex =
                    static_cast<std::ptrdiff_t>(document["objects"].size());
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

                const EntityId entity = EcsView::FromEnttEntity(raw);
                const GameObject object = world.FindGameObject(entity);
                json objectJson = {
                    {"name", std::string{object.GetName()}},
                    {"tag", std::string{object.GetTag()}},
                    {"enabled", object.IsEnabled()},
                    {"parent", parentIndex},
                    {"components", json::array()}};

                for(const Schema& schema : schemas)
                {
                    if(!schema.persistent)
                    {
                        continue;
                    }
                    SerializationValue value{};
                    if(!SaveComponentValue(
                           world.GetHandle(),
                           entity,
                           schema.id,
                           value))
                    {
                        continue;
                    }
                    objectJson["components"].push_back({
                        {"type", {
                            {"ownerModuleId", schema.ownerModuleId},
                            {"localName", schema.localName}}},
                        {"fields", ToJson(value)}});
                }

                const auto behaviours = world.GetBehaviours(entity);
                if(!behaviours.empty())
                {
                    objectJson["behaviours"] = json::array();
                    for(const auto& behaviour : behaviours)
                    {
                        objectJson["behaviours"].push_back({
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
            return SerializeToFile(
                filepath,
                SerializeDocument(world, documentPath));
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
            const auto scenePath = document.value("scenePath", filepath);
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
