struct FragmentInput
{
    [[vk::location(0)]] float4 color : COLOR0;
    [[vk::location(1)]] float2 local : TEXCOORD0;
    [[vk::location(2)]] nointerpolation float3 stroke : TEXCOORD1;
};

[shader("fragment")]
float4 main(FragmentInput input) : SV_Target
{
    const float2 closest = float2(clamp(input.local.x, 0, input.stroke.x), 0);
    const float distance = length(input.local - closest);
    const float radius = input.stroke.y;
    const float fade = max(input.stroke.z, 1e-3);
    const float coverage = 1.0 - smoothstep(radius - fade, radius + fade, distance);
    if (coverage <= 0.0) discard;
    const float alpha = coverage * input.color.a;
    return float4(input.color.rgb * alpha, alpha);
}
