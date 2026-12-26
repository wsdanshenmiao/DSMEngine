#include "PbrDlssValidationScripts.h"

#include "Component/NativeScript.h"
#include "Component/NativeScriptComponent.h"
#include "Component/TransformComponent.h"
#include "GameObject.h"
#include "ProjectRuntime.h"

#include <cmath>
#include <memory>
#include <string_view>

namespace DSM::PbrValidation
{
    namespace
    {
        constexpr std::string_view kMovingScriptType =
            "pbr.dlss-validation.motion";
        constexpr std::string_view kTransparentScriptType =
            "pbr.dlss-validation.transparent-motion";

        class DlssValidationMotionScript final : public NativeScript
        {
        public:
            DlssValidationMotionScript(
                GameObject owner,
                Math::Vector3 amplitude,
                float speed,
                float phase)
                : m_Owner(owner)
                , m_Amplitude(amplitude)
                , m_Speed(speed)
                , m_Phase(phase)
            {
            }

        protected:
            void OnAwake() override
            {
                TransformComponent transform =
                    m_Owner.GetComponent<TransformComponent>();
                if (transform.IsValid()) {
                    m_BasePosition = transform.GetPosition();
                    m_TransformValid = true;
                }
            }

            void OnUpdate(float) override
            {
                if (!m_TransformValid) {
                    return;
                }
                TransformComponent transform =
                    m_Owner.GetComponent<TransformComponent>();
                if (!transform.IsValid()) {
                    m_TransformValid = false;
                    return;
                }
                const float seconds = static_cast<float>(m_Frame) / 60.0f;
                const float angle = seconds * m_Speed + m_Phase;
                const Math::Vector3 offset{
                    float(m_Amplitude.Get(0)) * std::sin(angle),
                    float(m_Amplitude.Get(1)) * std::sin(angle * 1.7f),
                    float(m_Amplitude.Get(2))};
                transform.SetPosition(m_BasePosition + offset);
                ++m_Frame;
            }

        private:
            GameObject m_Owner{};
            Math::Vector3 m_Amplitude{};
            Math::Vector3 m_BasePosition{};
            float m_Speed = 1.0f;
            float m_Phase = 0.0f;
            uint64_t m_Frame = 0;
            bool m_TransformValid = false;
        };

        std::unique_ptr<NativeScript> CreateMovingScript(GameObject owner)
        {
            return std::make_unique<DlssValidationMotionScript>(
                owner,
                Math::Vector3{1.5f, 0.15f, 0.0f},
                1.4f,
                0.0f);
        }

        std::unique_ptr<NativeScript> CreateTransparentScript(GameObject owner)
        {
            return std::make_unique<DlssValidationMotionScript>(
                owner,
                Math::Vector3{0.35f, 0.0f, 0.0f},
                0.9f,
                0.7f);
        }

        bool IsValidationScript(std::string_view scriptType) noexcept
        {
            return scriptType == kMovingScriptType ||
                scriptType == kTransparentScriptType;
        }
    }

    bool RegisterDlssValidationScripts()
    {
        const bool moving = RegisterNativeScript(
            kMovingScriptType,
            &CreateMovingScript);
        const bool transparent = RegisterNativeScript(
            kTransparentScriptType,
            &CreateTransparentScript);
        if (!moving || !transparent) {
            if (moving) {
                (void)UnregisterNativeScript(kMovingScriptType);
            }
            if (transparent) {
                (void)UnregisterNativeScript(kTransparentScriptType);
            }
            return false;
        }
        return true;
    }

    void UnregisterDlssValidationScripts()
    {
        const Scene scene = Runtime::GetActiveScene();
        if (scene.IsValid()) {
            scene.ForEachObjectWithComponent<NativeScriptComponent>(
                [](GameObject object) {
                    NativeScriptComponent component =
                        object.GetComponent<NativeScriptComponent>();
                    if (IsValidationScript(component.GetScriptType())) {
                        component.Unbind();
                    }
                });
        }
        (void)UnregisterNativeScript(kMovingScriptType);
        (void)UnregisterNativeScript(kTransparentScriptType);
    }
}
