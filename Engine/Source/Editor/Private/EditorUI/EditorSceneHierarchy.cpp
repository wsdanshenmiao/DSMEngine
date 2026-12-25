#include "EditorSceneHierarchy.h"
#include "EditorUI/EditorUI.h"
#include "EditorRuntimeApi.h"
#include "Project.h"
#include "ProjectRuntime.h"
#include "DSMEngine.h"
#include "Event/KeyEvent.h"

#include <numbers>
#include <filesystem>
#include <algorithm>
#include <cctype>

#include <imgui_internal.h>

namespace DSM {
    EditorSceneHierarchy::EditorSceneHierarchy(EditorUI* editorUI)
        : Widget(editorUI)
    {
        m_Title = "Hierarchy";
        m_Flags |= ImGuiWindowFlags_HorizontalScrollbar;
    }

    void EditorSceneHierarchy::OnGUIEnabled()
    {
        bool isPlayMode = m_EditorUI->GetMenuBar().GetSceneState() == EditorMenuBar::SceneState::Play;
        if(isPlayMode){
            ImGui::BeginDisabled();
        }

        const Scene scene = Runtime::GetActiveScene();
        for(uint32_t index = 0; index < scene.GetRootObjectCount(); ++index){
            DrawEntityNode(scene.GetRootObject(index));
        }

        if(ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsWindowHovered()){
            m_SelectedObject = {};
        }

        // 处理拖放资源到层级面板的情况
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        auto center = Math::Vector2{viewport->GetCenter().x, viewport->GetCenter().y};
        auto size = Math::Vector2{viewport->Size.x, viewport->Size.y};
        auto rectMin = center - size * 0.5f;
        auto rectMax = center + size * 0.5f;
        ImRect rect(ImVec2{rectMin.Get(0), rectMin.Get(1)}, ImVec2{rectMax.Get(0), rectMax.Get(1)});
        if(ImGui::BeginDragDropTargetCustom(rect, ImGui::GetID("HierarchyViewport"))){
            if(auto payload = ImGui::AcceptDragDropPayload(Project::s_ContentBrowserDragDropPayload)){
                const char* path = static_cast<const char*>(payload->Data);
                auto filePath = std::filesystem::path(path);
                auto extension = filePath.extension().string();
                std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char ch) {
                    return static_cast<char>(std::tolower(ch));
                });

                if(Project::s_ModelFileExtensions.contains(extension)) {
                    (void)Runtime::EditorImportModel(scene, path);
                }
            }

            ImGui::EndDragDropTarget();
        }

        // 右键打开工具栏
        if (ImGui::BeginPopupContextWindow(0, ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
            if (ImGui::MenuItem("Create Empty GameObject"))
                (void)scene.CreateObject("Empty GameObject");

            ImGui::EndPopup();
        }

        for(const ObjectHandle object : m_ObjShouldDeleted){
            (void)scene.DestroyObject(object);
        }
        m_ObjShouldDeleted.clear();

        if(isPlayMode){
            ImGui::EndDisabled();
        }
    }

    void EditorSceneHierarchy::OnEvent(Event &event)
    {
        EventDispatcher dispatcher(event);
        dispatcher.Dispatch<KeyPressedEvent>([this](KeyPressedEvent& e){
            switch(e.GetKeyCode()){
                case KeyCode::Delete:{
                    if(m_SelectedObject.IsValid()){
                        const Scene scene = Runtime::GetActiveScene();
                        (void)scene.DestroyObject(m_SelectedObject.GetHandle());
                        m_SelectedObject = {};
                    }
                    break;
                }
                default:
                    break;
            }
            return false;
        });
    }

    // 绘制场景中实体的 UI 节点
    void EditorSceneHierarchy::DrawEntityNode(GameObject object)
    {
        if(!object.IsValid())
            return;

        const Scene scene = Runtime::GetActiveScene();
        const uint32_t childCount = object.GetChildCount();
        ImGuiTreeNodeFlags nodeFlags = ImGuiTreeNodeFlags_OpenOnDoubleClick |
            ImGuiTreeNodeFlags_SpanAvailWidth |
            ImGuiTreeNodeFlags_OpenOnArrow;
        if(childCount == 0){
            nodeFlags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
        }

        const std::string_view name = object.GetName();

        const bool isSelected = m_SelectedObject == object;
        if(isSelected){
            nodeFlags |= ImGuiTreeNodeFlags_Selected;
        }

        ImGui::PushID(static_cast<int>(object.GetHandle().value));

        bool opened = ImGui::TreeNodeEx(
            "##HierarchyNode",
            nodeFlags,
            "%.*s",
            static_cast<int>(name.size()),
            name.data());
        // 当前节点被选中
        if(ImGui::IsItemClicked()){
            m_SelectedObject = object;
        }

        // 右键打开工具栏
        bool entityDelete = false;
        GameObject newChild{};
        if(ImGui::BeginPopupContextItem()){
            if(ImGui::MenuItem("Delete GameObject")){
                entityDelete = true;
            }
            if (ImGui::MenuItem("Create Empty GameObject")){
				newChild = scene.CreateObject("Empty GameObject");
            }

            ImGui::EndPopup();
        }

        if(childCount > 0 && opened){
            for (uint32_t index = 0; index < childCount; ++index) {
                DrawEntityNode(object.GetChild(index));
            }
            ImGui::TreePop();
        }

        ImGui::PopID();

        if (entityDelete) {
            m_ObjShouldDeleted.push_back(object.GetHandle());
            if (isSelected) {
                m_SelectedObject = {};
            }
        }

        if(newChild.IsValid()){
            newChild.SetParent(object);
		}
    }


}
