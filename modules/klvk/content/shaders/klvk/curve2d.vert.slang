struct Constants
{
    float2 viewport_size;
    float thickness;
    float antialias;
};

#ifdef KLVK_OPENGL
[[vk::binding(7, 0)]] ConstantBuffer<Constants> pc;
#else
[[vk::push_constant]] Constants pc;
#endif

struct Segment
{
    [[vk::location(0)]] float2 a;
    [[vk::location(1)]] float2 b;
    [[vk::location(2)]] float4 color_a;
    [[vk::location(3)]] float4 color_b;
};

struct VertexOutput
{
    float4 position : SV_Position;
    [[vk::location(0)]] float4 color : COLOR0;
    [[vk::location(1)]] float2 local : TEXCOORD0;
    [[vk::location(2)]] nointerpolation float3 stroke : TEXCOORD1;
};

static const float2 corners[6] = {
    float2(0, -1), float2(1, -1), float2(1, 1),
    float2(0, -1), float2(1, 1), float2(0, 1),
};

[shader("vertex")]
#ifdef KLVK_OPENGL
VertexOutput main(Segment segment)
{
    uint index = klvkVertexID();
#else
VertexOutput main(Segment segment, uint index : SV_VertexID)
{
#endif
    const float2 corner = corners[index];
    const float2 delta = segment.b - segment.a;
    const float len = length(delta);
    const float2 tangent = len > 1e-4 ? delta / len : float2(1, 0);
    const float2 normal = float2(-tangent.y, tangent.x);
    const float radius = 0.5 * pc.thickness;
    const float margin = radius + pc.antialias;
    const float cap = pc.antialias > 0.5 ? margin : 0.5 * radius;
    const float2 offset = float2(lerp(-cap, len + cap, corner.x), margin * corner.y);
    const float2 pixel = segment.a + tangent * offset.x + normal * offset.y;
    VertexOutput output;
    output.position = float4(pixel * 2.0 / pc.viewport_size, 0, 1);
    output.color = lerp(segment.color_a, segment.color_b, corner.x);
    output.local = offset;
    output.stroke = float3(len, radius, pc.antialias);
    return output;
}
