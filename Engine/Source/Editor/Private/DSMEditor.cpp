#include "DSMEditor.h"
#include "DSMEngine.h"
#include "Macro.h"
#include "Renderer/GraphicsRenderer.h"
#include "Window.h"
#include "Input/InputSystem.h"
#include "EditorUI/EditorUI.h"
#include "Project.h"
#include "ProjectRuntime.h"

#include <filesystem>
#include <imgui.h>

namespace DSM{
    DSMEditor::DSMEditor() = default;
    DSMEditor::~DSMEditor() = default;

    void DSMEditor::StartEditor(DSMEngine *engine)
    {
        if(engine == nullptr){
            return;
        }
        m_Engine = engine;

        m_EditorUI = std::make_unique<EditorUI>(this);
    }

    bool DSMEditor::RunFrame()
    {
        if (m_Engine == nullptr || !m_Engine->IsRunning()) {
            return false;
        }

        if (m_EditorUI != nullptr && m_EditorUI->NeedsProjectLayoutRebuild()) {
            RebuildEditorUIForProjectChange();
        }

        if(m_ShouldResizeRenderer && m_ResizeWidth > 0 && m_ResizeHeight > 0) {
            if (auto renderer = GetEngineGlobalContext().renderer) {
                renderer->ResizeRenderTexture(m_ResizeWidth, m_ResizeHeight);
            }
            m_ShouldResizeRenderer = false;
            m_ResizeWidth = m_ResizeHeight = 0;
        }

        m_Engine->Update();
        // ImGui 在渲染帧末处理事件，提供下一帧使用的语义化输入。
        if (auto input = GetEngineGlobalContext().inputSystem;
            input != nullptr && ImGui::GetCurrentContext() != nullptr) {
            const auto& io = ImGui::GetIO();
            CameraInputState state{};
            state.forward = static_cast<int>(ImGui::IsKeyDown(ImGuiKey_W)) -
                static_cast<int>(ImGui::IsKeyDown(ImGuiKey_S));
            state.strafe = static_cast<int>(ImGui::IsKeyDown(ImGuiKey_D)) -
                static_cast<int>(ImGui::IsKeyDown(ImGuiKey_A));
            state.rotate = ImGui::IsMouseDragging(ImGuiMouseButton_Right);
            state.mouseDeltaX = io.MouseDelta.x;
            state.mouseDeltaY = io.MouseDelta.y;
            input->SetCameraInputOverride(state);
        }
        return m_Engine->IsRunning();
    }

    void DSMEditor::RebuildEditorUIForProjectChange()
    {
        std::string previousLayoutPath;
        if (ImGui::GetCurrentContext() != nullptr) {
            if (const char* iniFilename = ImGui::GetIO().IniFilename; iniFilename != nullptr) {
                previousLayoutPath = iniFilename;
            }
        }

        m_EditorUI->SaveCurrentLayout();
        if (auto renderer = GetEngineGlobalContext().renderer; renderer != nullptr) {
            if (auto device = renderer->GetDevice(); device != nullptr) {
                device->WaitForIdle();
            }
        }

        m_EditorUI.reset();
        m_EditorUI = std::make_unique<EditorUI>(this);

        const char* newLayoutPath = ImGui::GetIO().IniFilename;
        DSM_CORE_INFO("项目根变化，已重建 EditorUI。布局: '{}' -> '{}'",
            previousLayoutPath.empty() ? "<disabled>" : previousLayoutPath,
            newLayoutPath != nullptr ? newLayoutPath : "<disabled>");
    }

    void DSMEditor::Run()
    {
        while (RunFrame()) {
        }
    }

    void DSMEditor::ShutDownEditor()
    {
        // 退出时先保存当前的项目
        (void)Runtime::SaveProject(Project::GetInstance().GetFilePath().c_str());
        if (auto input = GetEngineGlobalContext().inputSystem) {
            input->ClearCameraInputOverride();
        }
        m_EditorUI.reset();
        m_Engine = nullptr;
    }
}
