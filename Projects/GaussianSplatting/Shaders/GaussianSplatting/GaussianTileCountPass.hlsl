#include "/GameShaders/GaussianSplatting/GaussianCommon.hlsli"

StructuredBuffer<GaussianProjectedGpu> projected : register(t0);
RWStructuredBuffer<uint> tileCounts : register(u0);
RWStructuredBuffer<uint> stats : register(u1);
ConstantBuffer<GaussianFrameConstants> frameConstants : register(b0);

[numthreads(256, 1, 1)]
void TileCountCS(uint3 dispatchId : SV_DispatchThreadID)
{
    uint gaussianIndex = dispatchId.x;
    if (gaussianIndex >= frameConstants.grid.z)
    {
        return;
    }

    GaussianProjectedGpu value = projected[gaussianIndex];
    if (value.stats.x == 0u)
    {
        return;
    }

    uint hitCount = 0u;
    for (uint tileY = value.tileBounds.y; tileY <= value.tileBounds.w; ++tileY)
    {
        for (uint tileX = value.tileBounds.x; tileX <= value.tileBounds.z; ++tileX)
        {
            uint tileIndex = TileIndex(
                tileX,
                tileY,
                frameConstants.grid.x);
            uint previousCount = 0u;
            InterlockedAdd(tileCounts[tileIndex], 1u, previousCount);
            InterlockedMax(stats[2], previousCount + 1u);
            ++hitCount;
        }
    }

    if (hitCount > 0u)
    {
        InterlockedAdd(stats[0], hitCount);
        InterlockedAdd(stats[3], 1u);
    }
}
