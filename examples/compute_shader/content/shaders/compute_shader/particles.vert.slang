// Port of particles.vert. COLOR_FUNCTION is a specialization constant
// (constant_id 0, matching particles.shader.json).

#ifdef KLVK_OPENGL
#ifndef COLOR_FUNCTION
#define COLOR_FUNCTION 0
#endif
#else
[[vk::constant_id(0)]] const int COLOR_FUNCTION = 0;
#endif

struct Particle
{
    [[vk::location(0)]] float4 position : POSITION;
    [[vk::location(1)]] float4 velocity : TEXCOORD0;
};

struct Graphics
{
    float4x4 mvp;
    float4 color;
    float4 body_a;
    float4 body_b;
};

#ifdef KLVK_OPENGL
[[vk::binding(7, 0)]] ConstantBuffer<Graphics> graphics;
#else
[[vk::push_constant]] Graphics graphics;
#endif

struct VertexOutput
{
    float4 position : SV_Position;
    float point_size : SV_PointSize;
    [[vk::location(0)]] float4 color : COLOR0;
};

[shader("vertex")]
VertexOutput main(Particle particle)
{
    VertexOutput output;
    output.position = mul(graphics.mvp, float4(particle.position.xyz, 1.0));
    output.point_size = 2.0;

    if (COLOR_FUNCTION == 1)
    {
        const float3 v = abs(normalize(particle.velocity.xyz));
        const float mc = max(max(v.x, max(v.y, v.z)), 0.1);
        output.color = float4(v / mc, graphics.color.a);
    }
    else if (COLOR_FUNCTION == 2)
    {
        const float4 slow = float4(1, 0, 0, graphics.color.a);
        const float4 fast = float4(1, 1, 1, graphics.color.a);
        const float speed = length(particle.velocity.xyz);
        output.color = lerp(slow, fast, clamp(speed / 350.0f, 0.0f, 1.0f));
    }
    else
    {
        output.color = graphics.color;
    }
    return output;
}
