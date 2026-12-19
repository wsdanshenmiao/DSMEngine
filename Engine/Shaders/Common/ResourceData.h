#ifndef __CONSTANTBUFFERS_HLSLI__
#define __CONSTANTBUFFERS_HLSLI__


#if defined(__cplusplus)
using float2 = DSM::Math::Vector2;
using float3 = DSM::Math::Vector3;
using float4 = DSM::Math::Vector4;
using float3x3 = DSM::Math::Matrix3;
using float4x4 = DSM::Math::Matrix4;
using uint = uint32_t;
#endif

#define MAX_DIRECTIONAL_LIGHT_COUNT 4
#define MAX_SHADOWED_DIRECTIONAL_LIGHT_COUNT 4
#define MAX_CASCADES_PER_LIGHT 4
#define MAX_LIGHT_COUNT_PER_TILE 128

namespace ShaderResource{

    enum MaterialTex
    {
        kBaseColor, kDiffuseRoughness, kMetalness, kOcclusion, kEmissive, kNormal, kNumTextures
    };

    struct MaterialData
    {
        float4 baseColor;
        float4 emissiveColor;
        float normalTexScale;
        float metallicFactor;
        float roughnessFactor;
        float alphaCutoff;
        int alphaMode;
        int textureIndex[MaterialTex::kNumTextures];
        float pad;
    };

    struct MeshData
    {
        float4x4 world;
        float4x4 worldIT;
    };

    struct PassConstants
    {
        float4x4 view;
        float4x4 viewInv;
        float4x4 proj;
        float4x4 projInv;
        float4 renderTargetSize;
        float4 nearFarZ;
        float3 cameraPos;
        float deltaTime;
    };

    struct SkyboxConstants
    {
        float4x4 invViewProj;
        float4 cameraPos;
        bool isReversedZ;
    };

    struct SSAOConstants
    {
        float4x4 proj;
        float4x4 projInv;
        float sampleCount;
        float occlusionRadius;
        float depthBias;
        uint contrast;
        uint isReversedZ;
        float pad0;
        float pad1;
        float pad2;
    };

    struct SSAOBlurConstants
    {
        float4x4 proj;
        float blurRadius;
        float depthSigma;
        float normalPower;
        uint isHorizontal;
        uint isReversedZ;
        float depthBias;
        float pad1;
        float pad2;
    };

    struct LightData
    {
        uint dirLightCount;
        uint otherLightCount;
    };

    struct DirectionalLightData
    {
        float4 color;
        float4 direction;
        float4 shadowData;
    };

    struct OtherLightData
    {
        float4 color;
        float4 direction;
        float4 positionAndRange;
        float4 spotAngle;   // inner and outer angle
        float4 shadowData;
    };

    struct OtherLightShadowData
    {
        float4x4 shadowMatrix;
        float4 shadowParams;
    };

    struct ShadowConstants
    {
        // 级联到远平面的距离
        float4 cascadeFarPlaneDist;
        
        float recMaxDistance;
        float recDistanceFade;
        float cascadeFade;

        uint cascadeCount;

        float2 directionalShadowMapSize;
        float2 otherShadowMapSize;
    };
    
    struct TileBasedLightingConstants
    {
        float4x4 proj;
        float4 screenSizeAndCameraNearFar;
        uint lightCount;
        float pad[3];
    };

    struct TileInfo
    {
        uint lightMask[MAX_LIGHT_COUNT_PER_TILE / 32];
    };
}

#endif
