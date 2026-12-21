#pragma once
#ifndef __MATERIAL_H__
#define __MATERIAL_H__

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>

#include "Runtime/Graphics/Texture.h"
#include "Runtime/Math/MathCommon.h"
#include "Runtime/RenderCore/Shader/Shader.h"
#include "Shaders/Common/ResourceData.h"


namespace DSM {
    class Material
    {
    public:
        enum class AlphaMode : uint8_t
        {
            Opaque = 0,
            Mask = 1,
            Blend = 2
        };

        Material(std::shared_ptr<Shader> shader)
            : m_Shader(std::move(shader)) {}

        const Math::Vector4& GetBaseColor() const noexcept { return m_BaseColor; }
        void SetBaseColor(const Math::Vector4& color) noexcept { m_BaseColor = color; }

        const Math::Vector4& GetEmissiveColor() const noexcept { return m_EmissiveColor; }
        void SetEmissiveColor(const Math::Vector4& color) noexcept { m_EmissiveColor = color; }

        float GetNormalTexScale() const noexcept { return m_NormalTexScale; }
        void SetNormalTexScale(float scale) noexcept { m_NormalTexScale = scale; }

        float GetMetallicFactor() const noexcept { return m_MetallicFactor; }
        void SetMetallicFactor(float factor) noexcept { m_MetallicFactor = factor; }

        float GetRoughnessFactor() const noexcept { return m_RoughnessFactor; }
        void SetRoughnessFactor(float factor) noexcept { m_RoughnessFactor = factor; }

        TextureHandle GetTexture(ShaderResource::MaterialTex index) const noexcept { return m_Textures[index]; }
        void SetTexture(ShaderResource::MaterialTex index, const TextureHandle& texture) noexcept { m_Textures[index] = texture; }

        inline auto GetTextures() const noexcept { return m_Textures; }
        inline void SetTextures(std::array<TextureHandle, ShaderResource::kNumTextures> tex) noexcept { m_Textures = std::move(tex); }

        inline bool IsBothSide() const noexcept { return m_BothSide; }
        inline void SetBothSide(bool bothSide) noexcept { m_BothSide = bothSide; }

        inline AlphaMode GetAlphaMode() const noexcept { return m_AlphaMode; }
        inline void SetAlphaMode(AlphaMode alphaMode) noexcept { m_AlphaMode = alphaMode; }

        inline float GetAlphaCutoff() const noexcept { return m_AlphaCutoff; }
        inline void SetAlphaCutoff(float alphaCutoff) noexcept { m_AlphaCutoff = alphaCutoff; }

        inline bool IsTransparent() const noexcept { return m_AlphaMode == AlphaMode::Blend; }
        inline bool IsAlphaMasked() const noexcept { return m_AlphaMode == AlphaMode::Mask; }
        inline void SetTransparent(bool transparent) noexcept
        {
            m_AlphaMode = transparent ? AlphaMode::Blend : AlphaMode::Opaque;
        }

    private:
        std::shared_ptr<Shader> m_Shader{};
        
        std::array<TextureHandle, ShaderResource::kNumTextures> m_Textures{};
        Math::Vector4 m_BaseColor{1.0f, 1.0f, 1.0f, 1.0f};
        Math::Vector4 m_EmissiveColor{0.0f, 0.0f, 0.0f, 0.0f};
        float m_NormalTexScale{1.0f};
        float m_MetallicFactor{0.0f};
        float m_RoughnessFactor{1.0f};
        float m_AlphaCutoff{0.5f};

        bool m_BothSide{false};
        AlphaMode m_AlphaMode{AlphaMode::Opaque};
    };
} // namespace DSM


#endif // !__MATERIAL_H__
