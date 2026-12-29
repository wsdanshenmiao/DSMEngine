#include "PbrDlssValidationScripts.h"

#include "PbrValidationComponent.h"
#include "Behaviour.h"
#include "Component/Light.h"
#include "Component/MeshRenderer.h"
#include "Component/Transform.h"
#include "ComponentRegistration.h"
#include "GameObject.h"
#include "ProjectRuntime.h"
#include "World.h"

#include <charconv>
#include <cmath>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace DSM::PbrValidation
{
    namespace
    {
        constexpr std::string_view kOwnerModuleId = "pbr.runtime";
        constexpr std::string_view kMovingScriptType =
            "pbr.dlss-validation.motion";
        constexpr std::string_view kTransparentScriptType =
            "pbr.dlss-validation.transparent-motion";

        std::string EncodeMotionData(const DlssValidationMotionData& data)
        {
            char speedBuffer[32]{};
            const auto speed = std::to_chars(
                std::begin(speedBuffer),
                std::end(speedBuffer),
                data.motionSpeed,
                std::chars_format::general);
            if(speed.ec != std::errc{})
            {
                throw std::runtime_error("无法编码项目组件浮点数据");
            }
            return std::string{speedBuffer, speed.ptr} + "," +
                std::to_string(data.fixtureId);
        }

        DlssValidationMotionData DecodeMotionData(std::string_view payload)
        {
            const size_t separator = payload.find(',');
            if(separator == std::string_view::npos)
            {
                throw std::runtime_error("项目组件数据缺少分隔符");
            }
            DlssValidationMotionData data{};
            const auto speed = std::from_chars(
                payload.data(),
                payload.data() + separator,
                data.motionSpeed);
            const auto fixture = std::from_chars(
                payload.data() + separator + 1,
                payload.data() + payload.size(),
                data.fixtureId);
            if(speed.ec != std::errc{} ||
                fixture.ec != std::errc{} ||
                speed.ptr != payload.data() + separator ||
                fixture.ptr != payload.data() + payload.size())
            {
                throw std::runtime_error("项目组件数据格式无效");
            }
            return data;
        }

        class DlssValidationMotionBehaviour : public Behaviour
        {
        public:
            DlssValidationMotionBehaviour(
                Math::Vector3 amplitude,
                float speed,
                float phase)
                : m_Amplitude(amplitude)
                , m_Speed(speed)
                , m_Phase(phase)
            {
            }

            void OnAttach() override
            {
                if(const DlssValidationMotionData* motion =
                       TryGet<DlssValidationMotionData>())
                {
                    m_Speed = motion->motionSpeed;
                }
                if(const LocalTransformData* transform =
                       TryGet<LocalTransformData>())
                {
                    m_BasePosition = transform->position;
                    m_TransformValid = true;
                }
            }

            void OnUpdate(float) override
            {
                if(!m_TransformValid)
                {
                    return;
                }
                LocalTransformData* transform =
                    TryGet<LocalTransformData>();
                if(transform == nullptr)
                {
                    m_TransformValid = false;
                    return;
                }
                const float seconds = static_cast<float>(m_Frame) / 60.0f;
                const float angle = seconds * m_Speed + m_Phase;
                const Math::Vector3 offset{
                    float(m_Amplitude.Get(0)) * std::sin(angle),
                    float(m_Amplitude.Get(1)) * std::sin(angle * 1.7f),
                    float(m_Amplitude.Get(2))};
                transform->position = m_BasePosition + offset;
                ++m_Frame;
            }

        private:
            Math::Vector3 m_Amplitude{};
            Math::Vector3 m_BasePosition{};
            float m_Speed{1.0f};
            float m_Phase{};
            uint64_t m_Frame{};
            bool m_TransformValid{};
        };

        class MovingBehaviour final : public DlssValidationMotionBehaviour
        {
        public:
            MovingBehaviour()
                : DlssValidationMotionBehaviour(
                      Math::Vector3{1.5f, 0.15f, 0.0f},
                      1.4f,
                      0.0f)
            {
            }
        };

        class TransparentMovingBehaviour final
            : public DlssValidationMotionBehaviour
        {
        public:
            TransparentMovingBehaviour()
                : DlssValidationMotionBehaviour(
                      Math::Vector3{0.35f, 0.0f, 0.0f},
                      0.9f,
                      0.7f)
            {
            }
        };
    }

    bool RegisterValidationComponent(World world)
    {
        if(!world.IsValid())
        {
            return false;
        }
        ComponentRegistrationOptions options{};
        options.ownerModuleId = kOwnerModuleId;
        options.save = [](const void* raw, std::string& output)
        {
            const auto* data =
                static_cast<const DlssValidationMotionData*>(raw);
            output = EncodeMotionData(*data);
        };
        options.load = [](void* raw, std::string_view input)
        {
            *static_cast<DlssValidationMotionData*>(raw) =
                DecodeMotionData(input);
        };
        return RegisterComponent<DlssValidationMotionData>(
            world.GetHandle(),
            std::move(options)) == ComponentRegistrationResult::Ok;
    }

    bool ValidateValidationComponent(World world)
    {
        if(!world.IsValid())
        {
            return false;
        }

        const auto findMotionObjects =
            [&](GameObject& moving, GameObject& transparent)
        {
            for(const GameObject root : world.GetRootGameObjects())
            {
                if(root.GetName() == "DlssValidation_Moving")
                {
                    moving = root;
                }
                else if(root.GetName() ==
                    "DlssValidation_Transparent")
                {
                    transparent = root;
                }
            }
        };
        const auto hasEngineComponents =
            [&](const GameObject& moving, const GameObject& transparent)
        {
            bool hasLight = false;
            for(const GameObject root : world.GetRootGameObjects())
            {
                hasLight |= root.Has<LightData>();
            }
            return moving.IsValid() &&
                transparent.IsValid() &&
                moving.Has<LocalTransformData>() &&
                moving.Has<MeshRendererData>() &&
                transparent.Has<LocalTransformData>() &&
                transparent.Has<MeshRendererData>() &&
                hasLight;
        };
        const auto hasMotionData =
            [](const GameObject& moving, const GameObject& transparent)
        {
            const auto* movingMotion =
                moving.TryGet<DlssValidationMotionData>();
            const auto* transparentMotion =
                transparent.TryGet<DlssValidationMotionData>();
            return movingMotion != nullptr &&
                std::abs(movingMotion->motionSpeed - 1.4f) < 0.0001f &&
                movingMotion->fixtureId == 1 &&
                transparentMotion != nullptr &&
                std::abs(transparentMotion->motionSpeed - 0.9f) <
                    0.0001f &&
                transparentMotion->fixtureId == 2;
        };

        GameObject moving{};
        GameObject transparent{};
        findMotionObjects(moving, transparent);
        if(!moving.IsValid() && !transparent.IsValid())
        {
            // 其他场景仍需能通过项目验证；DLSS 验证逻辑只在对应场景对象存在时启用。
            return true;
        }
        bool valid = hasEngineComponents(moving, transparent) &&
            hasMotionData(moving, transparent);
        if(!valid)
        {
            return false;
        }

        const Math::Vector3 beforeMoving =
            moving.Get<LocalTransformData>().position;
        world.RunPhase(UpdatePhase::Update, 1.0f / 60.0f);
        world.RunPhase(UpdatePhase::Update, 1.0f / 60.0f);
        const Math::Vector3 afterMoving =
            moving.Get<LocalTransformData>().position;
        const bool movedBeforeRoundTrip =
            !(afterMoving - beforeMoving).NearZero();
        valid &= movedBeforeRoundTrip;

        const bool roundTripped = Runtime::VerifySceneRoundTrip();
        valid &= roundTripped;
        moving = {};
        transparent = {};
        findMotionObjects(moving, transparent);
        valid &= hasEngineComponents(moving, transparent) &&
            hasMotionData(moving, transparent);
        if(!valid)
        {
            return false;
        }

        const Math::Vector3 beforeRoundTripStep =
            moving.Get<LocalTransformData>().position;
        world.RunPhase(UpdatePhase::Update, 1.0f / 60.0f);
        world.RunPhase(UpdatePhase::Update, 1.0f / 60.0f);
        const Math::Vector3 afterRoundTripStep =
            moving.Get<LocalTransformData>().position;
        const bool movedAfterRoundTrip =
            !(afterRoundTripStep - beforeRoundTripStep).NearZero();
        valid &= movedAfterRoundTrip;
        return valid;
    }

    bool RegisterDlssValidationScripts()
    {
        World world = Runtime::GetActiveWorld();
        if(!world.IsValid())
        {
            return false;
        }
        BehaviourRegistrationOptions options{};
        options.ownerModuleId = kOwnerModuleId;
        const auto moving = world.RegisterBehaviour<MovingBehaviour>(
            kMovingScriptType,
            options);
        if(moving != BehaviourRegistrationResult::Ok)
        {
            return false;
        }
        const auto transparent =
            world.RegisterBehaviour<TransparentMovingBehaviour>(
                kTransparentScriptType,
                options);
        if(transparent != BehaviourRegistrationResult::Ok)
        {
            (void)world.UnregisterBehaviour(
                kMovingScriptType,
                kOwnerModuleId);
            return false;
        }
        if(!RegisterValidationComponent(world))
        {
            (void)world.UnregisterBehaviour(
                kTransparentScriptType,
                kOwnerModuleId);
            (void)world.UnregisterBehaviour(
                kMovingScriptType,
                kOwnerModuleId);
            return false;
        }
        return true;
    }

    void UnregisterDlssValidationScripts()
    {
        const std::string owner{kOwnerModuleId};
        (void)Runtime::UnloadProjectModule(owner.c_str());
    }

    bool ValidateDlssValidationComponent()
    {
        return ValidateValidationComponent(Runtime::GetActiveWorld());
    }
}
