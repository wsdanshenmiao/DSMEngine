#pragma once

#define GAUSSIAN_TILE_SIZE 16u
#define GAUSSIAN_DEPTH_BITS 14u
#define GAUSSIAN_DEPTH_BUCKETS (1u << GAUSSIAN_DEPTH_BITS)

struct GaussianBaseGpu
{
    float4 center;
    float4 rotation;
    float4 scaleOpacity;
};

struct GaussianShGpu
{
    float4 coefficients[16];
};

struct GaussianProjectedGpu
{
    float4 centerDepthConicA;
    float4 conicBConicCBoundsMin;
    float4 boundsMaxRadiusDepth;
    float4 colorOpacity;
    uint4 tileBounds;
    uint4 stats;
};

struct GaussianSortEntry
{
    uint keyLow;
    uint keyHigh;
    uint value;
    uint reserved;
};

struct GaussianFrameConstants
{
    row_major float4x4 view;
    float4 viewport;
    float4 cameraPositionNear;
    float4 projection;
    float4 radius;
    uint4 grid;
    uint4 control;
    float4 background;
};

struct GaussianSortConstants
{
    uint shift;
    uint entryCount;
    uint groupCount;
    uint reserved;
};

float3 QuaternionRotateVector(float4 q, float3 value)
{
    float3 qv = q.xyz;
    return value + 2.0f * cross(qv, cross(qv, value) + q.w * value);
}

float3x3 QuaternionToRotation(float4 rotation)
{
    float x = rotation.x;
    float y = rotation.y;
    float z = rotation.z;
    float w = rotation.w;
    float xx = x * x;
    float yy = y * y;
    float zz = z * z;
    float xy = x * y;
    float xz = x * z;
    float yz = y * z;
    float wx = w * x;
    float wy = w * y;
    float wz = w * z;
    return float3x3(
        1.0f - 2.0f * (yy + zz), 2.0f * (xy - wz), 2.0f * (xz + wy),
        2.0f * (xy + wz), 1.0f - 2.0f * (xx + zz), 2.0f * (yz - wx),
        2.0f * (xz - wy), 2.0f * (yz + wx), 1.0f - 2.0f * (xx + yy));
}

float3 EvaluateGaussianSh(
    GaussianShGpu sh,
    uint shDegree,
    float3 direction)
{
    const float shC0 = 0.28209479177387814f;
    const float shC1 = 0.4886025119029199f;
    const float shC2[5] = {
        1.0925484305920792f,
        -1.0925484305920792f,
        0.31539156525252005f,
        -1.0925484305920792f,
        0.5462742152960396f};
    const float shC3[7] = {
        -0.5900435899266435f,
        2.890611442640554f,
        -0.4570457994644658f,
        0.3731763325901154f,
        -0.4570457994644658f,
        1.445305721320277f,
        -0.5900435899266435f};

    float x = direction.x;
    float y = direction.y;
    float z = direction.z;
    float3 result = shC0 * sh.coefficients[0].rgb;
    if (shDegree > 0)
    {
        result +=
            -shC1 * y * sh.coefficients[1].rgb +
            shC1 * z * sh.coefficients[2].rgb -
            shC1 * x * sh.coefficients[3].rgb;
    }
    if (shDegree > 1)
    {
        float xx = x * x;
        float yy = y * y;
        float zz = z * z;
        float xy = x * y;
        float yz = y * z;
        float xz = x * z;
        result +=
            shC2[0] * xy * sh.coefficients[4].rgb +
            shC2[1] * yz * sh.coefficients[5].rgb +
            shC2[2] * (2.0f * zz - xx - yy) * sh.coefficients[6].rgb +
            shC2[3] * xz * sh.coefficients[7].rgb +
            shC2[4] * (xx - yy) * sh.coefficients[8].rgb;
    }
    if (shDegree > 2)
    {
        float xx = x * x;
        float yy = y * y;
        float zz = z * z;
        float xy = x * y;
        result +=
            shC3[0] * y * (3.0f * xx - yy) * sh.coefficients[9].rgb +
            shC3[1] * xy * z * sh.coefficients[10].rgb +
            shC3[2] * y * (4.0f * zz - xx - yy) * sh.coefficients[11].rgb +
            shC3[3] * z * (2.0f * zz - 3.0f * xx - 3.0f * yy) *
                sh.coefficients[12].rgb +
            shC3[4] * x * (4.0f * zz - xx - yy) * sh.coefficients[13].rgb +
            shC3[5] * z * (xx - yy) * sh.coefficients[14].rgb +
            shC3[6] * x * (xx - 3.0f * yy) * sh.coefficients[15].rgb;
    }
    return max(result + 0.5f, 0.0f);
}

uint DepthBucket(float depth, float nearZ)
{
    float normalized = saturate(1.0f - nearZ / depth);
    return min(
        uint(normalized * float(GAUSSIAN_DEPTH_BUCKETS - 1u)),
        GAUSSIAN_DEPTH_BUCKETS - 1u);
}

uint TileIndex(uint tileX, uint tileY, uint tileCountX)
{
    return tileY * tileCountX + tileX;
}
