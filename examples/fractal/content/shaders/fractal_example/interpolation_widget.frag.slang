[[vk::binding(0, 0)]] Sampler2D u_color_table;

struct FragmentInput
{
    [[vk::location(0)]] float2 uv : TEXCOORD0;
};

[shader("fragment")]
float4 main(FragmentInput input): SV_Target
{
    uint width, height;
    u_color_table.GetDimensions(width, height);
    const int index = int(saturate(input.uv.x) * (width - 1));
    return float4(u_color_table.Load(int3(index, 0, 0)).rgb, 1);
}
