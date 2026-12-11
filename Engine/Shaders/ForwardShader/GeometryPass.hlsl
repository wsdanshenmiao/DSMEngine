#include "/EngineShaders/Common/ResourceData.h"
#include "/EngineShaders/Common/Common.hlsli"

struct Attributes
{
    float3 posOS : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

struct Varyings
{
    float4 posCS : SV_POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

StructuredBuffer<ShaderResource::MeshData> gMeshBuffer : register(t0);
StructuredBuffer<ShaderResource::MaterialData> gMaterialBuffer : register(t1);
Texture2D gTextures[] : register(t0, space1);

cbuffer gObjectConstants : register(b0)
{
    int gObjectIndex;
    int gMaterialIndex;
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
    output.uv = input.uv;
    return output;
}


float2 GeometryPassPS(Varyings input) : SV_TARGET0
{
    ShaderResource::MaterialData matData = gMaterialBuffer[gMaterialIndex];
    Texture2D baseColorTex = gTextures[matData.textureIndex[ShaderResource::kBaseColor]];
    float alpha = baseColorTex.Sample(gAnisoWrapSampler, input.uv).a * matData.baseColor.a;
    if (matData.alphaMode == 1 && alpha < matData.alphaCutoff)
    {
        discard;
    }

    // 压缩法线
    return EncodeFloat3ToFloat2(normalize(input.normal));
}
