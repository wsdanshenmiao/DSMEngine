#include "/EngineShaders/Common/ResourceData.h"
#include "/EngineShaders/Common/Common.hlsli"

struct Attributes
{
    float3 posOS : POSITION;
    float3 normal : NORMAL;
};

struct Varyings
{
    float4 posCS : SV_POSITION;
    float3 normal : NORMAL;
};

StructuredBuffer<ShaderResource::MeshData> gMeshBuffer : register(t0);

cbuffer gObjectConstants : register(b0)
{
    int gObjectIndex;
}
cbuffer gPassConstants : register(b1)
{
    float4x4 gView;
    float4x4 gProj;
}

// 用于 PreZ Pass 的渲染管线
Varyings GeometryPassVS(Attributes input)
{
    Varyings output;
    ShaderResource::MeshData meshCB = gMeshBuffer[gObjectIndex];
    float4 posWS = mul(float4(input.posOS, 1.0), meshCB.world);
    float3 normal = mul(normalize(input.normal), (float3x3)meshCB.worldIT);
    normal = mul(normal, (float3x3)gView);
    float4x4 viewProj = mul(gView, gProj);
    output.posCS = mul(posWS, viewProj);
    output.normal = normal;
    return output;
}


float2 GeometryPassPS(Varyings input) : SV_TARGET0
{
    // 压缩法线
    return EncodeFloat3ToFloat2(normalize(input.normal));
}
