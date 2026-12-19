#include "/GameShaders/GaussianSplatting/GaussianCommon.hlsli"

StructuredBuffer<GaussianProjectedGpu> projected : register(t0);
RWStructuredBuffer<uint> tileCursors : register(u0);
RWStructuredBuffer<GaussianSortEntry> sortEntries : register(u1);
RWStructuredBuffer<uint> stats : register(u2);
ConstantBuffer<GaussianFrameConstants> frameConstants : register(b0);

[numthreads(256, 1, 1)]
void TileScatterCS(uint3 dispatchId : SV_DispatchThreadID)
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

    uint recordCapacity = frameConstants.control.x;
    uint depthBucket = uint(value.boundsMaxRadiusDepth.w);
    for (uint tileY = value.tileBounds.y; tileY <= value.tileBounds.w; ++tileY)
    {
        for (uint tileX = value.tileBounds.x; tileX <= value.tileBounds.z; ++tileX)
        {
            uint tileIndex = TileIndex(
                tileX,
                tileY,
                frameConstants.grid.x);
            uint destination = 0u;
            InterlockedAdd(tileCursors[tileIndex], 1u, destination);
            if (destination >= recordCapacity)
            {
                InterlockedAdd(stats[1], 1u);
                continue;
            }

            GaussianSortEntry entry;
            entry.keyLow = gaussianIndex;
            entry.keyHigh = (tileIndex << GAUSSIAN_DEPTH_BITS) | depthBucket;
            entry.value = gaussianIndex;
            entry.reserved = tileIndex;
            sortEntries[destination] = entry;
        }
    }
}
