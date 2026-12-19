#include "/GameShaders/GaussianSplatting/GaussianCommon.hlsli"

StructuredBuffer<GaussianProjectedGpu> projected : register(t0);
StructuredBuffer<GaussianSortEntry> sortEntries : register(t1);
StructuredBuffer<uint> tileOffsets : register(t2);
RWTexture2D<float4> outputColor : register(u0);
ConstantBuffer<GaussianFrameConstants> frameConstants : register(b0);

[numthreads(8, 8, 1)]
void RasterCS(uint3 dispatchId : SV_DispatchThreadID)
{
    uint width = uint(frameConstants.viewport.x);
    uint height = uint(frameConstants.viewport.y);
    if (dispatchId.x >= width || dispatchId.y >= height)
    {
        return;
    }

    uint2 pixel = dispatchId.xy;
    uint2 tile = pixel / GAUSSIAN_TILE_SIZE;
    uint tileIndex = TileIndex(
        tile.x,
        tile.y,
        frameConstants.grid.x);
    uint start = tileOffsets[tileIndex];
    uint end = min(
        tileOffsets[tileIndex + 1u],
        start + frameConstants.control.w);

    float2 pixelCenter = float2(pixel) + 0.5f;
    float3 accumulatedColor = 0.0f;
    float transmittance = 1.0f;
    float accumulatedDepth = 0.0f;
    float accumulatedAlpha = 0.0f;

    for (uint recordIndex = start; recordIndex < end; ++recordIndex)
    {
        GaussianSortEntry record = sortEntries[recordIndex];
        GaussianProjectedGpu gaussian = projected[record.value];
        float2 delta = pixelCenter - gaussian.centerDepthConicA.xy;
        float power = -0.5f * (
            gaussian.centerDepthConicA.w * delta.x * delta.x +
            2.0f * gaussian.conicBConicCBoundsMin.x * delta.x * delta.y +
            gaussian.conicBConicCBoundsMin.y * delta.y * delta.y);
        if (power > 0.0f || power < -80.0f)
        {
            continue;
        }

        float alpha = min(
            gaussian.colorOpacity.w * exp(power),
            0.999f);
        if (alpha < frameConstants.radius.z)
        {
            continue;
        }

        float weight = transmittance * alpha;
        accumulatedColor += weight * gaussian.colorOpacity.rgb;
        accumulatedDepth += weight * gaussian.centerDepthConicA.z;
        accumulatedAlpha += weight;
        transmittance *= 1.0f - alpha;
        if (transmittance < 1e-4f)
        {
            break;
        }
    }

    float coverage = saturate(accumulatedAlpha);
    uint debugMode = frameConstants.control.z;
    float4 output;
    if (debugMode == 1u)
    {
        output = float4(coverage, coverage, coverage, 1.0f);
    }
    else if (debugMode == 2u)
    {
        float depth = coverage > 1e-5f ? accumulatedDepth / coverage : 0.0f;
        float visualization = saturate(
            (depth - frameConstants.cameraPositionNear.w) /
            max(frameConstants.projection.z - frameConstants.cameraPositionNear.w, 1e-5f));
        output = float4(visualization, visualization, visualization, 1.0f);
    }
    else
    {
        float3 composite =
            accumulatedColor + frameConstants.background.rgb * transmittance;
        output = float4(saturate(composite), 1.0f);
    }
    outputColor[pixel] = output;
}
