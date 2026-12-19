#ifndef __SSAOBLUR__HLSL__
#define __SSAOBLUR__HLSL__

#include "/EngineShaders/Common/Common.hlsli"
#include "/EngineShaders/Common/ResourceData.h"
#include "/EngineShaders/Common/Passes/SSAOCommon.hlsli"

// 一个线程组中有 256 个线程
#define THREAD_SIZE 256

// 最大模糊半径
static const uint sMaxBlurRadius = 5;

ConstantBuffer<ShaderResource::SSAOBlurConstants> gSSAOBlurConstants : register(b0);

RWTexture2D<float> gOutput : register(u0);
Texture2D<float> gBlurTexture : register(t0);
// 用于判断是否需要模糊
Texture2D<float2> gNormalTexture : register(t1);
Texture2D<float> gDepthTexture : register(t2);
StructuredBuffer<float> gBlurWeights : register(t3);


// 使用共享内存缓存采样的结果，避免重复的采样
// x: AO, yz: encoded normal, w: raw depth
groupshared float4 gCache[THREAD_SIZE + 2 * sMaxBlurRadius];

void StoreToCache(uint index, float2 texelCoord, float2 invTexelSize, float2 fullTexelSize)
{
    float ao = gBlurTexture[uint2(texelCoord)];
    float2 blockCenterUV = (texelCoord + 0.5f) * invTexelSize;
    SSAOCenterSurface center = LoadSSAOCenterSurface(
        gDepthTexture,
        gNormalTexture,
        gPointBorderSampler,
        blockCenterUV,
        fullTexelSize,
        gSSAOBlurConstants.proj,
        max(gSSAOBlurConstants.depthBias, 0.0f),
        gSSAOBlurConstants.isReversedZ);
    float2 encodedNormal = center.valid
        ? EncodeFloat3ToFloat2(center.normalVS)
        : float2(0.5f, 0.5f);
    gCache[index] = float4(ao, encodedNormal, center.rawDepth);
}

[numthreads(THREAD_SIZE, 1, 1)]
void SSAOBlurCS(int3 groupThreadID : SV_GroupThreadID, int3 dispatchThreadID : SV_DispatchThreadID)
{
    int blurRadius = clamp(int(gSSAOBlurConstants.blurRadius), 0, int(sMaxBlurRadius));
    bool isHorizontal = gSSAOBlurConstants.isHorizontal != 0u;
    int width, height;
    gBlurTexture.GetDimensions(width, height);
    uint fullWidth, fullHeight;
    gDepthTexture.GetDimensions(fullWidth, fullHeight);

    float2 invTexelSize = 1.0 / float2(width, height);
    float2 fullTexelSize = 1.0 / float2(fullWidth, fullHeight);

    // 线程组边缘的像素也需要模糊，因此需要在共享内存中额外储存线程组边界外的值
    if (groupThreadID.x < blurRadius) {
        // 若纹理的大小不能被线程数整除，会有多余的线程，需要进行索引限制
        int index = max(0, dispatchThreadID.x - blurRadius);
        float2 clampUV = isHorizontal ? float2(index, dispatchThreadID.y) : float2(dispatchThreadID.y, index);
        StoreToCache(groupThreadID.x, clampUV, invTexelSize, fullTexelSize);
    }
    if (groupThreadID.x >= THREAD_SIZE - blurRadius) {
        int index = min(isHorizontal ? (width - 1) : (height - 1), dispatchThreadID.x + blurRadius);
        float2 clampUV = isHorizontal ? float2(index, dispatchThreadID.y) : float2(dispatchThreadID.y, index);
        StoreToCache(groupThreadID.x + blurRadius * 2, clampUV, invTexelSize, fullTexelSize);
    }

    // 当前线程负责的采样
    float2 uvHorizontal = float2(min(dispatchThreadID.xy, uint2(width, height) - 1));
    float2 uvVertical = float2(min(dispatchThreadID.yx, uint2(width, height) - 1));
    float2 uv = isHorizontal ? uvHorizontal : uvVertical;
    StoreToCache(groupThreadID.x + blurRadius, uv, invTexelSize, fullTexelSize);

    // 等待所有的线程完成采样
    GroupMemoryBarrierWithGroupSync();

    float4 val = gCache[groupThreadID.x + blurRadius];
    float centerAO = val.x;
    float3 centerNormal = DecodeFloat2ToFloat3(val.yz);
    float2 outputUV = isHorizontal ? dispatchThreadID.xy : dispatchThreadID.yx;
    bool centerIsBackground = IsSSAOBackgroundDepth(
        val.w,
        gSSAOBlurConstants.isReversedZ);
    if(centerIsBackground){
        gOutput[outputUV] = 1.0f;
        return;
    }
    float centerDepth = GetLinearDepth(val.w, gSSAOBlurConstants.proj);

    float depthSigma = max(gSSAOBlurConstants.depthSigma, 1e-4f);
    float normalPower = max(gSSAOBlurConstants.normalPower, 1.0f);

    // 进行模糊
    float ssao = centerAO * gBlurWeights[blurRadius];
    float weightSum = gBlurWeights[blurRadius];
    for (int i = 0; i <= blurRadius * 2; ++i) {
        if(i == blurRadius) continue;    // 中心点已经采样过

        float4 neighborVal = gCache[groupThreadID.x + i];
        bool neighborIsBackground = IsSSAOBackgroundDepth(
            neighborVal.w,
            gSSAOBlurConstants.isReversedZ);
        if(neighborIsBackground){
            continue;
        }

        float3 neighborNormal = DecodeFloat2ToFloat3(neighborVal.yz);
        float neighborDepth = GetLinearDepth(neighborVal.w, gSSAOBlurConstants.proj);
        float depthWeight = exp(-abs(centerDepth - neighborDepth) / depthSigma);
        float normalWeight = pow(
            saturate(dot(centerNormal, neighborNormal)), normalPower);
        float weight = gBlurWeights[i] * depthWeight * normalWeight;
        ssao += neighborVal.x * weight;
        weightSum += weight;
    }
    ssao /= weightSum;

    gOutput[outputUV] = ssao;
}

#endif
