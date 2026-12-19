#ifndef __SSAO_COMMON_HLSLI__
#define __SSAO_COMMON_HLSLI__

#include "/EngineShaders/Common/Common.hlsli"

struct SSAOCenterSurface
{
    float rawDepth;
    float linearDepth;
    float2 uv;
    float3 normalVS;
    bool valid;
};

bool IsSSAOBackgroundDepth(float depth, uint isReversedZ)
{
    if(isnan(depth) || isinf(depth)){
        return true;
    }
    return isReversedZ != 0u ? depth <= 0.0f : depth >= 1.0f;
}

// 对半分辨率像素对应的全分辨率 2x2 区域选择统一代表表面。
SSAOCenterSurface LoadSSAOCenterSurface(
    Texture2D<float> depthTexture,
    Texture2D<float2> normalTexture,
    SamplerState pointSampler,
    float2 blockCenterUV,
    float2 fullTexelSize,
    float4x4 proj,
    float depthBias,
    uint isReversedZ)
{
    static const float2 offsets[4] = {
        float2(-0.5f, -0.5f),
        float2(0.5f, -0.5f),
        float2(-0.5f, 0.5f),
        float2(0.5f, 0.5f)
    };

    SSAOCenterSurface result;
    result.rawDepth = isReversedZ != 0u ? 0.0f : 1.0f;
    result.linearDepth = 3.4e38f;
    result.uv = blockCenterUV;
    result.normalVS = 0.0f;
    result.valid = false;

    float rawDepths[4];
    float linearDepths[4];
    float2 sampleUVs[4];
    float3 normals[4];
    int validCount = 0;
    int nearestIndex = 0;
    float nearestDepth = 3.4e38f;
    float minDepth = 3.4e38f;
    float maxDepth = -3.4e38f;
    float rawDepthSum = 0.0f;
    float3 normalSum = 0.0f;

    [unroll]
    for(int sampleIndex = 0; sampleIndex < 4; ++sampleIndex){
        float2 sampleUV = clamp(
            blockCenterUV + offsets[sampleIndex] * fullTexelSize,
            fullTexelSize * 0.5f,
            1.0f - fullTexelSize * 0.5f);
        float rawDepth = depthTexture.SampleLevel(pointSampler, sampleUV, 0);
        rawDepths[sampleIndex] = rawDepth;
        linearDepths[sampleIndex] = 0.0f;
        sampleUVs[sampleIndex] = sampleUV;
        normals[sampleIndex] = 0.0f;
        if(IsSSAOBackgroundDepth(rawDepth, isReversedZ)){
            continue;
        }

        float linearDepth = GetLinearDepth(rawDepth, proj);
        float3 normal = DecodeFloat2ToFloat3(normalTexture.SampleLevel(pointSampler, sampleUV, 0));
        linearDepths[sampleIndex] = linearDepth;
        normals[sampleIndex] = normal;
        ++validCount;
        rawDepthSum += rawDepth;
        normalSum += normal;
        minDepth = min(minDepth, linearDepth);
        maxDepth = max(maxDepth, linearDepth);
        if(linearDepth < nearestDepth){
            nearestDepth = linearDepth;
            nearestIndex = sampleIndex;
        }
    }

    if(validCount == 0){
        return result;
    }

    float sameSurfaceThreshold = max(depthBias * 2.0f, 0.01f);
    bool useAverage = validCount == 4 && maxDepth - minDepth <= sameSurfaceThreshold;
    float centerRawDepth = rawDepths[nearestIndex];
    float centerLinearDepth = linearDepths[nearestIndex];
    float2 centerUV = sampleUVs[nearestIndex];
    float3 centerNormal = normals[nearestIndex];

    if(useAverage){
        float normalSumLengthSquared = dot(normalSum, normalSum);
        if(normalSumLengthSquared > 1e-6f){
            float3 averageNormal = normalSum * rsqrt(normalSumLengthSquared);
            if(dot(averageNormal, normals[nearestIndex]) > 0.9f){
                // 平均的是投影原始深度，后续重建视图坐标时不会混用线性深度。
                centerRawDepth = rawDepthSum / float(validCount);
                centerLinearDepth = GetLinearDepth(centerRawDepth, proj);
                centerUV = blockCenterUV;
                centerNormal = averageNormal;
            }
        }
    }

    if(dot(centerNormal, centerNormal) < 1e-6f){
        return result;
    }

    result.rawDepth = centerRawDepth;
    result.linearDepth = centerLinearDepth;
    result.uv = centerUV;
    result.normalVS = normalize(centerNormal);
    result.valid = true;
    return result;
}

#endif
