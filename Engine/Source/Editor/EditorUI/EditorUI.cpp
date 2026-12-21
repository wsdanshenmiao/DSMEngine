#include "EditorUI.h"
#include "Editor/DSMEditor.h"
#include "Runtime/Project/Project.h"
#include "Editor/EditorUI/EditorStyle.h"
#include "Editor/EditorUI/EditorConsole.h"
#include "Editor/EditorUI/EditorViewport.h"
#include "Editor/EditorUI/EditorProperties.h"
#include "Editor/EditorUI/EditorSceneHierarchy.h"
#include "Editor/EditorUI/EditorContentBrowser.h"
#include "Runtime/Core/Window.h"
#include "Runtime/Core/ContentPaths.h"
#include "Runtime/Core/Macro.h"
#include "Runtime/Core/Event/KeyEvent.h"
#include "Runtime/Scene/Scene.h"
#include "Runtime/Render/Renderer/GraphicsRenderer.h"
#include "Runtime/Scene/Object/GameObject.h"
#include "Runtime/Core/Input/InputSystem.h"
#include "Runtime/Platform/PlatformUtils.h"
#include "Runtime/Assets/TextureManager.h"
#include "DSM/ImGui/DSMImGui.h"
#include "DSM/PluginApi/DSMPluginManager.h"

#include <ImGuizmo.h>
#include <filesystem>
#include <string>

namespace DSM {
    namespace {
        void PluginUiText(void*, const char* value)
        {
            if (value != nullptr) {
                ImGui::TextUnformatted(value);
            }
        }

        int32_t PluginUiButton(void*, const char* label)
        {
            return label != nullptr && ImGui::Button(label) ? 1 : 0;
        }

        int32_t PluginUiCheckbox(void*, const char* label, int32_t* value)
        {
            if (label == nullptr || value == nullptr) {
                return 0;
            }
            bool checked = *value != 0;
            if (!ImGui::Checkbox(label, &checked)) {
                return 0;
            }
            *value = checked ? 1 : 0;
            return 1;
        }
    }

    EditorUI::EditorUI(DSMEditor* editor)
        :m_Editor(editor),
        m_ProjectRootAtLayoutInit(Project::GetInstance().GetProjectRoot().lexically_normal()),
        m_MenuBar(std::make_unique<EditorMenuBar>(this))
    {
        if (!DSMImGui_Initialize()) {
            throw std::runtime_error("无法初始化 DSMImGui");
        }

        ImGuiIO& io = ImGui::GetIO();
        InitializeLayoutPath();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.ConfigFlags |= ImGuiConfigFlags_IsSRGB;
        io.ConfigWindowsResizeFromEdges  = true;

        const auto robotoFontPath =
            ContentPaths::ResolveEngineContent("/Engine/Fonts/Roboto.ttf");
        const auto chineseFontPath =
            ContentPaths::ResolveEngineContent("/Engine/Fonts/STXIHEI.TTF");

        ImFontConfig latinConfig{};
        latinConfig.OversampleH = 2;
        latinConfig.OversampleV = 2;
        latinConfig.PixelSnapH = true;

        m_Font = io.Fonts->AddFontFromFileTTF(
            robotoFontPath.string().c_str(),
            12.0f,
            &latinConfig,
            io.Fonts->GetGlyphRangesDefault());
        if (m_Font == nullptr) {
            DSM_CORE_WARN("无法加载字体: {}", robotoFontPath.generic_string());
            m_Font = io.Fonts->AddFontDefault();
        }

        ImFontConfig chineseConfig{};
        chineseConfig.MergeMode = true;
        chineseConfig.OversampleH = 2;
        chineseConfig.OversampleV = 2;
        chineseConfig.PixelSnapH = true;
        if (io.Fonts->AddFontFromFileTTF(
                chineseFontPath.string().c_str(),
                12.0f,
                &chineseConfig,
                io.Fonts->GetGlyphRangesChineseFull()) == nullptr) {
            DSM_CORE_WARN("无法加载中文字体: {}", chineseFontPath.generic_string());
        }

        io.FontDefault = m_Font;
        
        // 根据不同的图形 API 初始化不同的 ImGui 后端
        DSMEngine::sm_GlobalContext.renderer->InitWindowUI(this);

        m_Widgets.push_back(std::make_unique<EditorViewport>(this));
        m_Widgets.push_back(std::make_unique<EditorStyle>(this));
        m_Widgets.push_back(std::make_unique<EditorConsole>(this));
        m_Widgets.push_back(std::make_unique<EditorSceneHierarchy>(this));
        m_Widgets.push_back(std::make_unique<EditorProperties>(this));
        m_Widgets.push_back(std::make_unique<EditorContentBrowser>(this));
    }

    bool EditorUI::NeedsProjectLayoutRebuild() const
    {
        return Project::GetInstance().GetProjectRoot().lexically_normal() !=
            m_ProjectRootAtLayoutInit;
    }

    void EditorUI::InitializeLayoutPath()
    {
        ImGuiIO& io = ImGui::GetIO();
        if (m_ProjectRootAtLayoutInit.empty()) {
            m_IniFilenameStorage.clear();
            io.IniFilename = nullptr;
            return;
        }

        auto& project = Project::GetInstance();
        std::error_code error;
        std::filesystem::create_directories(project.GetSavedDirectory(), error);
        if (error) {
            DSM_CORE_WARN("无法创建项目 Saved 目录 {}: {}",
                project.GetSavedDirectory().generic_string(), error.message());
        }

        m_IniFilenameStorage = (project.GetSavedDirectory() / "imgui.ini").generic_string();
        io.IniFilename = m_IniFilenameStorage.c_str();
    }

    void EditorUI::SaveCurrentLayout()
    {
        if (ImGui::GetCurrentContext() == nullptr) {
            return;
        }

        const char* iniFilename = ImGui::GetIO().IniFilename;
        if (iniFilename != nullptr && iniFilename[0] != '\0') {
            ImGui::SaveIniSettingsToDisk(iniFilename);
        }
    }

    EditorUI::~EditorUI()
    {
        DSMEngine::sm_GlobalContext.renderer->DestroyWindowUI();
        DSMImGui_Shutdown();
    }

    bool EditorUI::DrawProjectGateModal()
    {
        auto& project = Project::GetInstance();
        if(project.IsProjectOpen()) {
            return NeedsProjectLayoutRebuild();
        }

        auto projectFilters = std::vector<Utility::FileDialogs::FilterOption>{
            {"DSM Project Files", "*" + std::string(Project::s_ProjectFileExtension)}
        };

        auto applyProjectPathAndEnsureFolders = [](const std::filesystem::path& projectFilePath) {
            const std::filesystem::path projectDir = projectFilePath.parent_path();
            std::filesystem::create_directories(projectDir / Project::s_ContentFolderName);
            std::filesystem::create_directories(projectDir / Project::s_IntermediateFolderName);
            std::filesystem::create_directories(projectDir / Project::s_SavedFolderName);
        };

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::OpenPopup("##ProjectGateModal");
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(420.0f, 170.0f), ImGuiCond_Always);

        constexpr ImGuiWindowFlags modalFlags =
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoSavedSettings;

        if(ImGui::BeginPopupModal("##ProjectGateModal", nullptr, modalFlags)) {
            ImGui::TextUnformatted("No project is loaded");
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::TextUnformatted("Please create a new project or load an existing one");
            ImGui::Spacing();
            ImGui::Spacing();

            const float buttonWidth = 140.0f;
            const float totalButtonsWidth = buttonWidth * 2.0f + ImGui::GetStyle().ItemSpacing.x;
            const float startX = (ImGui::GetWindowSize().x - totalButtonsWidth) * 0.5f;
            ImGui::SetCursorPosX(startX > 0.0f ? startX : 0.0f);

            if(ImGui::Button("Create Project", ImVec2(buttonWidth, 0.0f))) {
                auto projPath = Utility::FileDialogs::SaveFile(projectFilters, "Create Project");
                if(!projPath.empty()) {
                    std::filesystem::path projectFilePath = projPath[0];
                    applyProjectPathAndEnsureFolders(projectFilePath);
                    project.SaveProject(projPath[0]);
                    ImGui::CloseCurrentPopup();
                }
            }

            ImGui::SameLine();
            if(ImGui::Button("Load Project", ImVec2(buttonWidth, 0.0f))) {
                auto projPath = Utility::FileDialogs::OpenFile(projectFilters, "Load Project");
                if(!projPath.empty()) {
                    applyProjectPathAndEnsureFolders(std::filesystem::path(projPath[0]));
                    if (project.LoadProject(projPath[0])) {
                        ImGui::CloseCurrentPopup();
                    }
                }
            }

            ImGui::EndPopup();
        }

        return !project.IsProjectOpen() || NeedsProjectLayoutRebuild();
    }

    void EditorUI::OnGUI()
    {
        ImGuizmo::BeginFrame();
        // Begin dockspace window

        // We are using the ImGuiWindowFlags_NoDocking flag to make the parent window not dockable into,
        // because it would be confusing to have two docking targets within each others.
        ImGuiWindowFlags window_flags =
            ImGuiWindowFlags_NoDocking |
            ImGuiWindowFlags_NoTitleBar | 
            ImGuiWindowFlags_NoCollapse | 
            ImGuiWindowFlags_NoResize | 
            ImGuiWindowFlags_NoMove | 
            ImGuiWindowFlags_NoBringToFrontOnFocus | 
            ImGuiWindowFlags_NoNavFocus;
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::SetNextWindowViewport(viewport->ID);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

        // Important: note that we proceed even if Begin() returns false (aka window is collapsed).
        // This is because we want to keep our DockSpace() active. If a DockSpace() is inactive,
        // all active windows docked into it will lose their parent and become undocked.
        // We cannot preserve the docking relationship between an active window and an inactive docking, otherwise
        // any change of dockspace/settings would lead to windows being stuck in limbo and never being visible.
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        // Begin the dockspace window
        static bool dockspaceOpen = true;
        ImGui::Begin("DockSpace Demo", &dockspaceOpen, window_flags);
        ImGui::PopStyleVar(3);

        // Submit the DockSpace
        ImGuiIO& io = ImGui::GetIO();
        if (io.ConfigFlags & ImGuiConfigFlags_DockingEnable) {
            ImGuiID dockspace_id = ImGui::GetID("MyDockSpace");
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
            ImGui::DockSpace(dockspace_id, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_PassthruCentralNode);
            ImGui::PopStyleVar();
        }

        if(DrawProjectGateModal()) {
            ImGui::End();
            return;
        }

        for(auto& widget : m_Widgets){
            widget->OnGUI();
        }
        DSMEngine::sm_GlobalContext.scene->OnGUI();

        if (DSMPluginManager* manager = m_Editor->GetPluginManager(); manager != nullptr) {
            DSMEditorUiContextV1 ui{};
            ui.structSize = sizeof(ui);
            ui.text = &PluginUiText;
            ui.button = &PluginUiButton;
            ui.checkbox = &PluginUiCheckbox;
            const uint32_t panelCount = manager->GetPanelCount();
            for (uint32_t index = 0; index < panelCount; ++index) {
                DSMPluginPanelInfoV1 panel{};
                if (!manager->GetPanel(index, panel) || panel.title == nullptr) {
                    continue;
                }
                if (ImGui::Begin(panel.title)) {
                    manager->InvokePanel(index, &ui);
                }
                ImGui::End();
            }
        }
        m_MenuBar->OnGUI();

        // End the dockspace window
        ImGui::End();
    }

    void EditorUI::OnEvent(Event &event)
    {
        EventDispatcher dispatcher(event);
        dispatcher.Dispatch<KeyPressedEvent>([this](KeyPressedEvent& e){
            auto inputSystem = DSMEngine::sm_GlobalContext.inputSystem;
            bool isCtrlPressed = inputSystem->IsKeyPressed(KeyCode::LeftControl) || 
                inputSystem->IsKeyPressed(KeyCode::RightControl);
            switch (e.GetKeyCode()) {
            case KeyCode::S:{
                break;
            }
            default:
                break;
            }
            return false;
        });

        for(auto& widget : m_Widgets){
            widget->OnEvent(event);
        }
    }

    void EditorUI::OnScenePlay()
    {
        m_InactiveScene = DSMEngine::sm_GlobalContext.scene;
        DSMEngine::sm_GlobalContext.scene = std::make_shared<Scene>(*m_InactiveScene);
    }

    void EditorUI::OnSceneStop()
    {
        DSMEngine::sm_GlobalContext.scene = m_InactiveScene;
        m_InactiveScene = nullptr;
    }


} // namespace DSM
