#include "/GameShaders/GaussianSplatting/GaussianCommon.hlsli"

StructuredBuffer<uint> tileCounts : register(t0);
RWStructuredBuffer<uint> tileOffsets : register(u0);
RWStructuredBuffer<uint> tileCursors : register(u1);
ConstantBuffer<GaussianFrameConstants> frameConstants : register(b0);

[numthreads(1, 1, 1)]
void TilePrefixCS(uint3 dispatchId : SV_DispatchThreadID)
{
    if (dispatchId.x != 0u || dispatchId.y != 0u)
    {
        return;
    }

    uint runningCount = 0u;
    uint tileCount = frameConstants.grid.x * frameConstants.grid.y;
    for (uint tileIndex = 0u; tileIndex < tileCount; ++tileIndex)
    {
        tileOffsets[tileIndex] = runningCount;
        tileCursors[tileIndex] = runningCount;
        runningCount += tileCounts[tileIndex];
    }
    tileOffsets[tileCount] = runningCount;
}
