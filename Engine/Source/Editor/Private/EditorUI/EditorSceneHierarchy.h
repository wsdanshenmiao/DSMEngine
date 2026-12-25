#pragma once
#ifndef __EDITORSCENEHIERARCHY_h__
#define __EDITORSCENEHIERARCHY_h__

#include <memory>
#include <vector>

#include "EditorUI/Widget.h"
#include "GameObject.h"

namespace DSM {
    // 场景的层级面板 UI
    class EditorSceneHierarchy : public Widget
    {
    public:
        EditorSceneHierarchy(EditorUI* editorUI);
        ~EditorSceneHierarchy() noexcept override = default;

        void OnGUIEnabled() override;
        void OnEvent(Event& event) override;

        GameObject GetSelectedObject() const noexcept { return m_SelectedObject; }
        void SetSelectedObject(GameObject object) noexcept { m_SelectedObject = object; }

    private:
        void DrawEntityNode(GameObject object);

    private:
        GameObject m_SelectedObject{};
        std::vector<ObjectHandle> m_ObjShouldDeleted{};
    };

} // namespace DSM

#endif  // __EDITORSCENEHIERARCHY_h__
