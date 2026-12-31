[[vk::binding(0, 0)]] Sampler2D surface;

struct FragmentInput
{
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    [[vk::location(1)]] float4 color : COLOR0;
    [[vk::location(2)]] nointerpolation uint mode : TEXCOORD1;
};

[shader("fragment")]
float4 main(FragmentInput input) : SV_Target
{
    if (input.mode == 0) return input.color;
    const float4 texel = surface.Sample(input.uv);
    if (input.mode == 1) return float4(input.color.rgb, input.color.a * texel.r);
    if (input.mode == 2) return input.color * float4(texel.rrr, 1.0);
    return input.color * texel;
}
