#pragma once
#ifndef __LIGHT_DRAWER_H__
#define __LIGHT_DRAWER_H__

#include "ComponentDrawer.h"
#include "Component/Light.h"

namespace DSM
{
    struct LightDrawer : public IComponentDrawer
    {
        bool CanDraw(const GameObject& object) override
        {
            return object.Has<LightData>();
        }

        const char* GetName() override { return "Light"; }

        void DrawUI(const GameObject& object) override
        {
            LightData* light = object.TryGet<LightData>();
            if(light == nullptr)
            {
                return;
            }
            ImGui::PushItemWidth(-FLT_MIN);

            int type = static_cast<int>(light->kind);
            const char* items[] = {"Directional", "Point", "Spot"};
            DrawPropertyRow("Type", [&]()
            {
                if(ImGui::Combo("##Value", &type, items, IM_ARRAYSIZE(items)))
                {
                    light->kind = static_cast<LightKind>(type);
                }
            });

            float colorValues[4] = {
                float(light->color.Get(0)),
                float(light->color.Get(1)),
                float(light->color.Get(2)),
                float(light->color.Get(3))};
            DrawPropertyRow("Color", [&]()
            {
                if(DrawColorEditorRight(colorValues))
                {
                    light->color = Math::Vector4{
                        colorValues[0],
                        colorValues[1],
                        colorValues[2],
                        colorValues[3]};
                }
            });

            (void)DrawVec3Control("Direction", light->direction);
            (void)DrawVec3Control("Position", light->position);

            float range = light->range;
            float editedRange = DrawFloatControl(
                "Range",
                range,
                0.1f,
                0.0f,
                std::numeric_limits<float>::max());
            if(editedRange != range)
            {
                light->range = std::max(0.0f, editedRange);
            }

            float halfPi = std::numbers::pi_v<float> / 2.1f;
            float innerAngle = light->innerAngle;
            float editedInnerAngle = DrawSliderFloatControl(
                "Inner Angle",
                innerAngle,
                0.0f,
                halfPi);
            if(editedInnerAngle != innerAngle)
            {
                light->innerAngle = editedInnerAngle;
            }

            float outerAngle = light->outerAngle;
            float editedOuterAngle = DrawSliderFloatControl(
                "Outer Angle",
                outerAngle,
                editedInnerAngle,
                halfPi);
            if(editedOuterAngle != outerAngle)
            {
                light->outerAngle =
                    std::max(editedInnerAngle, editedOuterAngle);
            }
            ImGui::PopItemWidth();
        }

        void AddComponent(const GameObject& object) override
        {
            if(!object.Has<LightData>())
            {
                (void)object.AddComponent<LightData>();
            }
        }

        void RemoveComponent(const GameObject& object) override
        {
            object.RemoveComponent<LightData>();
        }
    };
}

#endif
