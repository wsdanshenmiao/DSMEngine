#pragma once
#ifndef _DSM_EDITOR_H_
#define _DSM_EDITOR_H_

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include "DSMEditorAPI.h"

namespace DSM {
    class DSMEngine;
    class Window;
    class GraphicsRenderer;
    class EditorUI;
    class Widget;
    class DSMPluginManager;

    class DSMEDITOR_API DSMEditor
    {
    public:
        DSMEditor();
        ~DSMEditor();
        DSMEditor(const DSMEditor&) = delete;
        DSMEditor& operator=(const DSMEditor&) = delete;
        void StartEditor(DSMEngine* engine);
        bool RunFrame();
        void Run();
        void ShutDownEditor();

        DSMEngine* GetEngine() const { return m_Engine; }
        void SetPluginManager(DSMPluginManager* pluginManager) { m_PluginManager = pluginManager; }
        DSMPluginManager* GetPluginManager() const { return m_PluginManager; }

        void SetShouldResizeRenderer(size_t width, size_t height) {
            m_ShouldResizeRenderer = true;
            m_ResizeWidth = std::max(width, 1zu);
            m_ResizeHeight = std::max(height, 1zu);
        }

    private:
        void RebuildEditorUIForProjectChange();

    private:
        std::unique_ptr<EditorUI> m_EditorUI;
        DSMEngine* m_Engine;
        DSMPluginManager* m_PluginManager = nullptr;
        bool m_ShouldResizeRenderer = false;
        size_t m_ResizeWidth = 0;
        size_t m_ResizeHeight = 0;
    };
} // namespace DSM

#endif
