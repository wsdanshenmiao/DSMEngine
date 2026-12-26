#ifndef __TAAPASS_HLSL__
#define __TAAPASS_HLSL__

#include "/EngineShaders/Common/Common.hlsli"


struct Varyings
{
    float4 posCS : SV_POSITION;
    float2 uv : TEXCOORD0;
};


cbuffer gTaaConstants : register(b0)
{
	float gHistoryWeight;
	float gVarianceClip;
    float2 gTexelSize;
    float2 gCurrentJitterUV;
}

Texture2D<float4> gCurrColor : register(t0);
Texture2D<float4> gHistoryColor : register(t1);
Texture2D<float2> gMotionVec : register(t2);
Texture2D<float> gDepthTex : register(t3);


bool CmpZGreater(float z1, float z2)
{
#if defined(REVERSED_Z)
    return z1 < z2;
#else
    return z1 > z2;
#endif
}

// 色调映射函数（将HDR映射到更稳定的空间）
float3 ToneMap(float3 color)
{
    // 使用简化的Reinhard色调映射
    return color / (color + 1.0f);
}

// 逆色调映射函数（恢复原始HDR）
float3 InverseToneMap(float3 toneMappedColor)
{
    // Reinhard逆映射
    return toneMappedColor / (1.0f - toneMappedColor);
}

// 用 uv 偏移表达整纹素偏移，避免 SampleLevel 的 offset 参数要求立即数
float4 SampleColor(Texture2D<float4> texture, float2 uv)
{
    float4 color = texture.SampleLevel(gLinearClampSampler, uv, 0, int2(0, 0));
    // 应用色调映射以获得更稳定的颜色空间
    color.rgb = ToneMap(color.rgb);
#if defined(USE_YCOCG)
    return float4(RGBToYCoCg(color.rgb), color.a);
#else
    return color;
#endif
}

float4 ResolveColor(float4 color)
{
#if defined(USE_YCOCG)
    color.rgb = YCoCgToRGB(color.rgb);
#endif
    // 应用逆色调映射以恢复HDR颜色空间
    color.rgb = InverseToneMap(color.rgb);
    return color;
}

// 将历史帧的颜色限制在当前帧颜色的一个范围内
void GetColorMinMax(float3 color, float3 historyCol, float2 uv, out float3 colorMin, out float3 colorMax)
{
    colorMin = color;
    colorMax = color;

    [unroll]
    for(int i = -1; i <= 1; ++i) {
        [unroll]
        for(int j = -1; j <= 1; ++j){
            if(i == 0 && j == 0) 
                continue;
            float3 color = SampleColor(gCurrColor, uv + float2(i, j) * gTexelSize).rgb;
            colorMin = min(colorMin, color);
            colorMax = max(colorMax, color);
        }
    }
}

float3 ClampColor(float3 color, float3 historyCol, float2 uv)
{
    float3 colorMin, colorMax;
    GetColorMinMax(color, historyCol, uv, colorMin, colorMax);
    return clamp(historyCol, colorMin, colorMax);
}

float3 ClipColor(float3 color, float3 historyCol, float2 uv)
{
    float3 colorMin, colorMax;
    GetColorMinMax(color, historyCol, uv, colorMin, colorMax);

    float3 rayOrigin = historyCol;
    float3 rayDir = color - historyCol;
    // 常量颜色/不变通道的方向为零，避免 rcp(0) 后出现 0 * Inf。
    float3 invDir = sign(rayDir) * rcp(max(abs(rayDir), 1e-6f));

    // 计算历史颜色到当前颜色的包围盒与射线的交点，将历史颜色限制在当前颜色的范围内
    float3 tMin = (colorMin - rayOrigin) * invDir;
    float3 tMax = (colorMax - rayOrigin) * invDir;
    float3 tEnter = min(tMin, tMax);
    float time = max(max(tEnter.x, tEnter.y), tEnter.z);
    time = saturate(time);

    return lerp(historyCol, color, time);
}

float2 FindClosestFragment3x3(float2 uv)
{
    float2 du = float2(gTexelSize.x, 0);
    float2 dv = float2(0, gTexelSize.y);

    float centerDepth = gDepthTex.Sample(gPointClampSampler, uv);
    float3 cloest = float3(uv, centerDepth);
    [unroll]
    for(int i = -1; i <= 1; ++i) {
        [unroll]
        for(int j = -1; j <= 1; ++j) {
            if(i == 0 && j == 0) 
                continue;

            float2 sampleUV = uv + du * i + dv * j;
            float depth = gDepthTex.Sample(gPointClampSampler, sampleUV);
            if(CmpZGreater(cloest.z, depth)) {
                cloest = float3(sampleUV, depth);
            }
        }
    }

    return cloest.xy;
}

Varyings TaaPassVS(uint vertexID : SV_VertexID)
{
    Varyings output;
    GetFullscreenTriangle(vertexID, output.posCS, output.uv);
    return output;
}

float4 TaaPassPS(Varyings input) : SV_TARGET
{
    // 输出与历史始终使用固定网格；当前输入则来自抖动光栅化网格。
    float2 rasterUV = input.uv + gCurrentJitterUV;
    float4 currCol = SampleColor(gCurrColor, rasterUV);
    if(gHistoryWeight <= 0.0f)
        return ResolveColor(currCol);

#if defined(USE_CLOSEST_FRAGMENT)
    float2 uv = FindClosestFragment3x3(rasterUV);
#else
    float2 uv = rasterUV;
#endif
    float2 motionVec = gMotionVec.Sample(gPointClampSampler, uv);
    // MotionVector 输出无 jitter 的当前帧到上一帧 UV 位移，
    // 当前采样仍位于抖动网格，因此这里只需补偿当前 jitter。
    float2 prevUV = rasterUV - motionVec - gCurrentJitterUV;
    if(any(prevUV < 0.5f * gTexelSize) || any(prevUV > 1.0f - 0.5f * gTexelSize))
        return ResolveColor(currCol);

    // 从历史帧中采样颜色，并进行颜色限制
    float4 histCol = SampleColor(gHistoryColor, prevUV);
#if defined(USE_COLOR_CLIP)
    histCol.rgb = ClipColor(currCol.rgb, histCol.rgb, rasterUV);
#else
    histCol.rgb = ClampColor(currCol.rgb, histCol.rgb, rasterUV);
#endif    

    // 根据运动矢量的长度计算拒绝率
    float historyWeight = saturate(gHistoryWeight - length(motionVec) * gVarianceClip);

    currCol = ResolveColor(currCol);
    histCol = ResolveColor(histCol);
    float3 finalCol = lerp(currCol.rgb, histCol.rgb, historyWeight);

    return float4(finalCol, currCol.a);
}


#endif // __TAAPASS_HLSL__
