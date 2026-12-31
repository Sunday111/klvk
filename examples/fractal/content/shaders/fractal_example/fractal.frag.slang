[[vk::binding(0, 0)]] Sampler2D u_color_table;

struct PushConstants
{
    float4 s2w_col0;  // columns of the screen-to-world matrix
    float4 s2w_col1;
    float4 s2w_col2;
    float2 u_resolution;
    float2 u_julia_constant;
    float2 u_fractal_power;
    int max_iterations;
    int inside_out_space;
    int color_mode;
    int quadratic;
    int2 padding;
};

#ifdef KLVK_OPENGL
[[vk::binding(7, 0)]] ConstantBuffer<PushConstants> pc;
#else
[[vk::push_constant]] PushConstants pc;
#endif

float3 palette(int index)
{
    return u_color_table.Load(int3(index, 0, 0)).rgb;
}

int wrap_index(int index)
{
    const int remainder = index % pc.max_iterations;
    return remainder < 0 ? remainder + pc.max_iterations : remainder;
}

float2 inside_out_warp(float2 pos, float2 center, float strength)
{
    const float2 dir = pos - center;
    const float dist = length(dir);
    if (dist < 0.001) return pos;
    const float inverted_dist = strength / dist;
    return center + normalize(dir) * inverted_dist;
}

float2 screen_point_to_world(float2 screen)
{
    // mat3(s2w_col0.xyz, s2w_col1.xyz, s2w_col2.xyz) * vec3(screen, 1), then .xy.
    return pc.s2w_col0.xy * screen.x + pc.s2w_col1.xy * screen.y + pc.s2w_col2.xy;
}

float2 complex_mult(float2 a, float2 b)
{
    return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

float2 complex_exp(float2 z)
{
    return exp(z.x) * float2(cos(z.y), sin(z.y));
}

float2 complex_power(float2 base, float2 power)
{
    const float r = length(base);
    const float theta = atan2(base.x, base.y);  // GLSL atan(y, x)
    const float2 log_z = float2(log(r), theta);
    const float2 exponent = complex_mult(power, log_z);
    return complex_exp(exponent);
}

float3 get_color(float smooth_iteration)
{
    const float index = clamp(smooth_iteration, 0.0, float(pc.max_iterations));
    const int lower = int(floor(index));
    const int upper = min(lower + 1, pc.max_iterations);
    const float t = index - float(lower);
    const float3 color_lower = palette(lower);
    const float3 color_upper = palette(upper);
    return lerp(color_lower, color_upper, t);
}

[shader("fragment")]
float4 main(float4 frag_coord: SV_Position): SV_Target
{
    const float2 c = pc.u_julia_constant;

#ifdef KLVK_OPENGL
    const float2 screen = frag_coord.xy;
#else
    const float2 screen = float2(frag_coord.x, pc.u_resolution.y - frag_coord.y);
#endif
    const float2 world = screen_point_to_world(screen);

    float2 z = world;
    if (pc.inside_out_space != 0)
    {
        const float2 world_center = screen_point_to_world(pc.u_resolution / 2);
        z = inside_out_warp(world, world_center, 1);
    }

    // Counting has one independent orbit per pixel. Its count can be coloured in the same invocation.
    int i = 0;
    if (pc.quadratic != 0)
    {
        for (; i < pc.max_iterations; ++i)
        {
            z = complex_mult(z, z) + c;
            if (dot(z, z) > 4) break;
        }
        return float4(palette(i), 1);
    }
    while (i != pc.max_iterations)
    {
        const float2 p = complex_power(z, pc.u_fractal_power) + c;
        if (dot(p, p) > 4) break;
        z = p;
        ++i;
    }

    if (pc.color_mode == 1)
    {
        const float pp = pc.max_iterations * dot(normalize(world), float2(1, 0));
        return float4(palette(wrap_index(int(pp) + i)), 1.0);
    }
    if (pc.color_mode == 2)
    {
        return float4(palette(wrap_index(int(pc.max_iterations * (world.x + world.y)) + i)), 1.0);
    }
    if (pc.color_mode == 3)
    {
        const float smooth_iteration = float(i) - log2(max(1.0f, log2(sqrt(length(z)))));
        return float4(get_color(smooth_iteration), 1.0);
    }
    if (pc.color_mode == 4)
    {
        const float smooth_iteration = float(i) - log2(log2(length(z)));
        return float4(get_color(smooth_iteration), 1.0);
    }
    return float4(palette(i), 1.0);
}
