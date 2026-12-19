#include "/EngineShaders/Common/Common.hlsli"
#include "/EngineShaders/Common/ResourceData.h"
#include "/EngineShaders/Common/Passes/SSAOCommon.hlsli"

#define MAX_SAMPLE_COUNT 16
#define THREAD_SIZE 16
#define TWO_PI 6.28318530718f

RWTexture2D<float> gSSAOOutput : register(u0);
Texture2D<float2> gNormalTex : register(t0);
Texture2D<float> gDepthTex : register(t1);

ConstantBuffer<ShaderResource::SSAOConstants> gSSAOConstants : register(b0);

// 单位半球采样核，z 分量表示法线方向。
static const float3 sSampleKernel[MAX_SAMPLE_COUNT] = {
    {0.538f,  0.169f, 0.826f},
    {-0.269f, 0.491f, 0.828f},
    {0.034f,  0.414f, 0.910f},
    {-0.186f, 0.057f, 0.981f},
    {0.114f,  0.375f, 0.920f},
    {-0.502f, 0.001f, 0.865f},
    {0.132f,  0.517f, 0.845f},
    {0.407f,  0.314f, 0.859f},
    {0.211f,  0.505f, 0.837f},
    {-0.232f, 0.710f, 0.665f},
    {0.103f,  0.193f, 0.976f},
    {0.372f,  0.099f, 0.923f},
    {-0.227f, -0.271f, 0.935f},
    {-0.043f, 0.706f, 0.707f},
    {-0.535f, -0.107f, 0.838f},
    {0.370f,  0.421f, 0.827f}
};

// 4x4 确定性旋转角，按 AO 像素平铺，取值对应 0 到 2π。
static const uint sNoiseRotationPattern[16] = {
    0, 8, 2, 10,
    12, 4, 14, 6,
    3, 11, 1, 9,
    15, 7, 13, 5
};

float3 GetTangent(float3 normal)
{
    float3 axis = abs(normal.z) < 0.999f ? float3(0, 0, 1) : float3(1, 0, 0);
    return normalize(cross(axis, normal));
}

[numthreads(THREAD_SIZE, THREAD_SIZE, 1)]
void SSAOCS(uint3 dispatchThreadID : SV_DispatchThreadID)
{
    int width, height;
    gSSAOOutput.GetDimensions(width, height);
    if(dispatchThreadID.x >= width || dispatchThreadID.y >= height){
        return;
    }

    float2 uv = (float2(dispatchThreadID.xy) + 0.5f) / float2(width, height);
    uint fullWidth, fullHeight;
    gDepthTex.GetDimensions(fullWidth, fullHeight);
    float2 fullTexelSize = 1.0f / float2(fullWidth, fullHeight);
    SSAOCenterSurface center = LoadSSAOCenterSurface(
        gDepthTex,
        gNormalTex,
        gPointClampSampler,
        uv,
        fullTexelSize,
        gSSAOConstants.proj,
        max(gSSAOConstants.depthBias, 0.0f),
        gSSAOConstants.isReversedZ);
    if(!center.valid){
        gSSAOOutput[dispatchThreadID.xy] = 1.0f;
        return;
    }

    // 获取视图空间的中心坐标。
    float4 posVS = GetViewPosition(center.uv, gSSAOConstants.projInv, center.rawDepth);
    float centerZ = center.linearDepth;
    float3 normal = center.normalVS;
    float occlusionRadius = max(gSSAOConstants.occlusionRadius, 1e-4f);
    float depthBias = max(gSSAOConstants.depthBias, 0.0f);

    // 绕法线旋转固定半球核。
    uint2 noiseCoord = dispatchThreadID.xy & uint2(3u, 3u);
    uint rotationIndex = noiseCoord.y * 4u + noiseCoord.x;
    float angle = float(sNoiseRotationPattern[rotationIndex]) * (TWO_PI / 15.0f);
    float sinAngle, cosAngle;
    sincos(angle, sinAngle, cosAngle);
    float3 tangent = GetTangent(normal);
    float3 bitangent = cross(normal, tangent);
    float3 tangentAxis = cosAngle * tangent + sinAngle * bitangent;
    float3 bitangentAxis = cosAngle * bitangent - sinAngle * tangent;

    float occlusion = 0;
    int validSampleCount = 0;
    int sampleCount = clamp(int(gSSAOConstants.sampleCount), 1, MAX_SAMPLE_COUNT);
    for(int i = 0; i < sampleCount; ++i){
        float sampleT = float(i + 1) / float(sampleCount);
        float sampleScale = lerp(0.1f, 1.0f, sampleT * sampleT);
        float3 sampleOffset =
            sSampleKernel[i].x * tangentAxis +
            sSampleKernel[i].y * bitangentAxis +
            sSampleKernel[i].z * normal;
        float3 samplePoint = posVS.xyz + sampleOffset * occlusionRadius * sampleScale;

        float4 samplePointCS = mul(float4(samplePoint, 1), gSSAOConstants.proj);
        if(samplePointCS.w <= 1e-5f){
            continue;
        }
        samplePointCS /= samplePointCS.w;
        float2 sampleUV = samplePointCS.xy * 0.5 + 0.5;
        sampleUV.y = 1 - sampleUV.y;   // 纹理坐标反转
        if(any(sampleUV < 0.0f) || any(sampleUV >= 1.0f)){
            continue;
        }

        float rawSampleDepth = gDepthTex.SampleLevel(gPointClampSampler, sampleUV, 0);
        if(IsSSAOBackgroundDepth(rawSampleDepth, gSSAOConstants.isReversedZ)){
            continue;
        }

        float sampleDepth = GetLinearDepth(rawSampleDepth, gSSAOConstants.proj);
        ++validSampleCount;

        // 只在采样半径内判断遮挡，并根据距离平滑衰减。
        float depthDelta = abs(sampleDepth - centerZ);
        if(depthDelta <= occlusionRadius && sampleDepth < samplePoint.z - depthBias){
            float rangeFade = saturate(1 - depthDelta / occlusionRadius);
            occlusion += rangeFade;
        }
    }

    float visibility = 1.0f;
    if(validSampleCount > 0){
        visibility = pow(
            saturate(1.0f - occlusion / float(validSampleCount)),
            float(max(gSSAOConstants.contrast, 1u)));
    }
    gSSAOOutput[dispatchThreadID.xy] = visibility;
}
