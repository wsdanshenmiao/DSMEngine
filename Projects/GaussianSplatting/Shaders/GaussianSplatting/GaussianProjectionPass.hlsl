#include "/GameShaders/GaussianSplatting/GaussianCommon.hlsli"

StructuredBuffer<GaussianBaseGpu> gaussians : register(t0);
StructuredBuffer<GaussianShGpu> sphericalHarmonics : register(t1);
RWStructuredBuffer<GaussianProjectedGpu> projected : register(u0);
ConstantBuffer<GaussianFrameConstants> frameConstants : register(b0);

GaussianProjectedGpu EmptyProjected()
{
    GaussianProjectedGpu value;
    value.centerDepthConicA = 0.0f;
    value.conicBConicCBoundsMin = 0.0f;
    value.boundsMaxRadiusDepth = 0.0f;
    value.colorOpacity = 0.0f;
    value.tileBounds = 0;
    value.stats = 0;
    return value;
}

[numthreads(256, 1, 1)]
void ProjectionCS(uint3 dispatchId : SV_DispatchThreadID)
{
    uint gaussianIndex = dispatchId.x;
    if (gaussianIndex >= frameConstants.grid.z)
    {
        return;
    }

    GaussianProjectedGpu output = EmptyProjected();
    GaussianBaseGpu gaussian = gaussians[gaussianIndex];
    float3 centerWorld = gaussian.center.xyz;
    float4 centerCamera4 = mul(float4(centerWorld, 1.0f), frameConstants.view);
    float3 centerCamera = centerCamera4.xyz;
    float depth = centerCamera.z;
    float nearZ = frameConstants.cameraPositionNear.w;
    float farZ = frameConstants.projection.z;
    if (depth <= nearZ || depth >= farZ)
    {
        projected[gaussianIndex] = output;
        return;
    }

    float tanFovX = frameConstants.projection.x;
    float tanFovY = frameConstants.projection.y;
    if (abs(centerCamera.x) > 1.3f * tanFovX * depth ||
        abs(centerCamera.y) > 1.3f * tanFovY * depth)
    {
        projected[gaussianIndex] = output;
        return;
    }

    float focalX = frameConstants.viewport.z;
    float focalY = frameConstants.viewport.w;
    float2 centerPixels = float2(
        frameConstants.viewport.x * 0.5f + centerCamera.x / depth * focalX,
        frameConstants.viewport.y * 0.5f - centerCamera.y / depth * focalY);

    float4 rotation = normalize(gaussian.rotation);
    float3x3 rotationMatrix = QuaternionToRotation(rotation);
    float3 scale = max(gaussian.scaleOpacity.xyz, 1e-8f);
    float3x3 scaledRotation = mul(
        rotationMatrix,
        float3x3(
            scale.x, 0.0f, 0.0f,
            0.0f, scale.y, 0.0f,
            0.0f, 0.0f, scale.z));
    float3x3 covarianceWorld = mul(scaledRotation, transpose(scaledRotation));

    float3x3 viewRotation = (float3x3)frameConstants.view;
    float3x3 covarianceCamera = mul(
        mul(transpose(viewRotation), covarianceWorld),
        viewRotation);

    float inverseDepth = 1.0f / depth;
    float2x3 jacobian = float2x3(
        focalX * inverseDepth,
        0.0f,
        -focalX * centerCamera.x * inverseDepth * inverseDepth,
        0.0f,
        -focalY * inverseDepth,
        focalY * centerCamera.y * inverseDepth * inverseDepth);
    float2x2 covariance2D = mul(
        jacobian,
        mul(covarianceCamera, transpose(jacobian)));
    covariance2D[0][0] += frameConstants.projection.w;
    covariance2D[1][1] += frameConstants.projection.w;

    float determinant =
        covariance2D[0][0] * covariance2D[1][1] -
        covariance2D[0][1] * covariance2D[1][0];
    if (!isfinite(determinant) || determinant <= 1e-12f)
    {
        projected[gaussianIndex] = output;
        return;
    }

    float3 conic = float3(
        covariance2D[1][1] / determinant,
        -covariance2D[0][1] / determinant,
        covariance2D[0][0] / determinant);
    float middle = 0.5f * (covariance2D[0][0] + covariance2D[1][1]);
    float delta = 0.5f * (covariance2D[0][0] - covariance2D[1][1]);
    float lambdaMaximum = middle + sqrt(max(
        delta * delta + covariance2D[0][1] * covariance2D[1][0],
        0.0f));
    float radius = clamp(
        3.0f * sqrt(max(lambdaMaximum, 0.0f)),
        frameConstants.radius.x,
        frameConstants.radius.y);

    float2 boundsMin = max(centerPixels - radius, 0.0f);
    float2 boundsMax = min(
        centerPixels + radius,
        frameConstants.viewport.xy);
    if (boundsMax.x <= boundsMin.x || boundsMax.y <= boundsMin.y)
    {
        projected[gaussianIndex] = output;
        return;
    }

    uint2 minimumTile = uint2(boundsMin) / GAUSSIAN_TILE_SIZE;
    uint2 maximumTile = min(
        uint2(ceil(boundsMax / float(GAUSSIAN_TILE_SIZE))) - 1u,
        frameConstants.grid.xy - 1u);
    float3 direction = normalize(centerWorld - frameConstants.cameraPositionNear.xyz);
    float3 color = EvaluateGaussianSh(
        sphericalHarmonics[gaussianIndex],
        frameConstants.control.y,
        direction);
    float opacity = saturate(gaussian.scaleOpacity.w);
    uint tileCount =
        (maximumTile.x - minimumTile.x + 1u) *
        (maximumTile.y - minimumTile.y + 1u);

    output.centerDepthConicA = float4(centerPixels, depth, conic.x);
    output.conicBConicCBoundsMin = float4(
        conic.y,
        conic.z,
        boundsMin);
    output.boundsMaxRadiusDepth = float4(
        boundsMax,
        radius,
        float(DepthBucket(depth, nearZ)));
    output.colorOpacity = float4(color, opacity);
    output.tileBounds = uint4(minimumTile, maximumTile);
    output.stats = uint4(1u, tileCount, 0u, 0u);
    projected[gaussianIndex] = output;
}
