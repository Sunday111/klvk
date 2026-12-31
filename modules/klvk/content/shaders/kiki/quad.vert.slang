struct PushConstants
{
    float2 inverse_half_extent;
};

#ifdef KLVK_OPENGL
[[vk::binding(7, 0)]] ConstantBuffer<PushConstants> pc;
#else
[[vk::push_constant]] PushConstants pc;
#endif

struct Quad
{
    [[vk::location(0)]] float2 origin : POSITION;
    [[vk::location(1)]] float2 horizontal : TEXCOORD0;
    [[vk::location(2)]] float2 vertical : TEXCOORD1;
    [[vk::location(3)]] float2 uv_min : TEXCOORD2;
    [[vk::location(4)]] float2 uv_max : TEXCOORD3;
    [[vk::location(5)]] float4 color : COLOR0;
    [[vk::location(6)]] uint mode : TEXCOORD4;
};

struct VertexOutput
{
    float4 position : SV_Position;
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    [[vk::location(1)]] float4 color : COLOR0;
    [[vk::location(2)]] nointerpolation uint mode : TEXCOORD1;
};

[shader("vertex")]
#ifdef KLVK_OPENGL
VertexOutput main(Quad quad)
{
    uint vertex = klvkVertexID();
#else
VertexOutput main(Quad quad, uint vertex : SV_VertexID)
{
#endif
    const float2 corner = float2(vertex & 1u, vertex >> 1);
    const float2 point = quad.origin + quad.horizontal * corner.x + quad.vertical * corner.y;
    const float2 clip = point * pc.inverse_half_extent - 1.0;
    VertexOutput output;
    output.position = float4(clip.x, -clip.y, 0.0, 1.0);
    output.uv = lerp(quad.uv_min, quad.uv_max, corner);
    output.color = quad.color;
    output.mode = quad.mode;
    return output;
}
