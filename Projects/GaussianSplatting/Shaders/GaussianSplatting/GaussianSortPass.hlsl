#include "/GameShaders/GaussianSplatting/GaussianCommon.hlsli"

StructuredBuffer<GaussianSortEntry> inputEntries : register(t0);
RWStructuredBuffer<GaussianSortEntry> outputEntries : register(u0);
RWStructuredBuffer<uint> histogramWrite : register(u0);
StructuredBuffer<uint> histogramRead : register(t0);
RWStructuredBuffer<uint> groupBasesWrite : register(u0);
StructuredBuffer<uint> groupBasesRead : register(t1);
ConstantBuffer<GaussianSortConstants> sortConstants : register(b0);
groupshared uint g_Digits[256];
groupshared uint g_Ranks[256];

uint EntryDigit(GaussianSortEntry entry, uint shift)
{
    if (shift < 32u)
    {
        return (entry.keyLow >> shift) & 15u;
    }
    return (entry.keyHigh >> (shift - 32u)) & 15u;
}

[numthreads(1, 1, 1)]
void SortHistogramCS(uint3 groupId : SV_GroupID)
{
    uint localCounts[16] = {
        0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
        0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
    uint groupStart = groupId.x * 256u;
    for (uint localIndex = 0u; localIndex < 256u; ++localIndex)
    {
        uint index = groupStart + localIndex;
        GaussianSortEntry entry;
        if (index < sortConstants.entryCount)
        {
            entry = inputEntries[index];
        }
        else
        {
            entry.keyLow = 0xffffffffu;
            entry.keyHigh = 0xffffffffu;
            entry.value = 0xffffffffu;
            entry.reserved = 0xffffffffu;
        }
        ++localCounts[EntryDigit(entry, sortConstants.shift)];
    }

    for (uint digit = 0u; digit < 16u; ++digit)
    {
        histogramWrite[groupId.x * 16u + digit] = localCounts[digit];
    }
}

[numthreads(16, 1, 1)]
void SortPrefixCS(uint3 dispatchId : SV_DispatchThreadID)
{
    uint digit = dispatchId.x;
    if (digit >= 16u)
    {
        return;
    }

    uint globalBase = 0u;
    for (uint previousDigit = 0u; previousDigit < digit; ++previousDigit)
    {
        for (uint countGroup = 0u;
             countGroup < sortConstants.groupCount;
             ++countGroup)
        {
            globalBase += histogramRead[countGroup * 16u + previousDigit];
        }
    }

    uint running = globalBase;
    for (uint group = 0u; group < sortConstants.groupCount; ++group)
    {
        uint index = group * 16u + digit;
        groupBasesWrite[index] = running;
        running += histogramRead[index];
    }
}

[numthreads(256, 1, 1)]
void SortScatterCS(uint3 groupId : SV_GroupID, uint3 dispatchId : SV_DispatchThreadID)
{
    uint threadIndex = dispatchId.x - groupId.x * 256u;
    uint groupStart = groupId.x * 256u;
    if (threadIndex == 0u)
    {
        uint localCounts[16] = {
            0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
            0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
        for (uint localIndex = 0u; localIndex < 256u; ++localIndex)
        {
            uint index = groupStart + localIndex;
            GaussianSortEntry entry;
            if (index < sortConstants.entryCount)
            {
                entry = inputEntries[index];
            }
            else
            {
                entry.keyLow = 0xffffffffu;
                entry.keyHigh = 0xffffffffu;
                entry.value = 0xffffffffu;
                entry.reserved = 0xffffffffu;
            }
            uint digit = EntryDigit(entry, sortConstants.shift);
            g_Digits[localIndex] = digit;
            g_Ranks[localIndex] = localCounts[digit];
            ++localCounts[digit];
        }
    }
    GroupMemoryBarrierWithGroupSync();

    uint index = groupStart + threadIndex;
    GaussianSortEntry entry;
    if (index < sortConstants.entryCount)
    {
        entry = inputEntries[index];
    }
    else
    {
        entry.keyLow = 0xffffffffu;
        entry.keyHigh = 0xffffffffu;
        entry.value = 0xffffffffu;
        entry.reserved = 0xffffffffu;
    }
    uint digit = g_Digits[threadIndex];
    uint destination =
        groupBasesRead[groupId.x * 16u + digit] +
        g_Ranks[threadIndex];
    if (destination < sortConstants.entryCount)
    {
        outputEntries[destination] = entry;
    }
}
