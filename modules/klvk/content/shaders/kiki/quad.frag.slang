[[vk::binding(0, 0)]] Sampler2D surface;

struct FragmentInput
{
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    [[vk::location(1)]] float4 color : COLOR0;
    [[vk::location(2)]] nointerpolation uint mode : TEXCOORD1;
};

float4 sampleImage(float2 uv, uint mode)
{
    if (mode < 4) return surface.Sample(uv);

    // Axis-aligned image. Split each footprint wider than a texel into two
    // overlapping linear samples, leaving native and magnified axes alone.
    uint width, height;
    surface.GetDimensions(width, height);
    const float2 texelSize = 1.0 / float2(width, height);
    const float2 dx = ddx(uv);
    const float2 dy = ddy(uv);
    const float2 offset = 0.5 * clamp(abs(dx) + abs(dy) - texelSize, 0.0, texelSize);
    if (all(offset == 0.0)) return surface.SampleGrad(uv, dx, dy);

    const float2 opposite = float2(offset.x, -offset.y);
    return 0.25 * (surface.SampleGrad(uv - offset, dx, dy) + surface.SampleGrad(uv + offset, dx, dy)
                 + surface.SampleGrad(uv - opposite, dx, dy) + surface.SampleGrad(uv + opposite, dx, dy));
}

[shader("fragment")]
float4 main(FragmentInput input) : SV_Target
{
    if (input.mode == 0) return input.color;
    const float4 texel = sampleImage(input.uv, input.mode);
    if (input.mode == 1) return float4(input.color.rgb, input.color.a * texel.r);
    if (input.mode == 2 || input.mode == 4) return input.color * float4(texel.rrr, 1.0);
    return input.color * texel;
}
