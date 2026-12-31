struct Instance
{
    [[vk::location(0)]] float2 translation;
    [[vk::location(1)]] float2 scale;
    [[vk::location(2)]] float4 color;
    [[vk::location(3)]] float rotation_radians;
};

struct PushConstants
{
    float4 col0;  // columns of the world-to-view matrix
    float4 col1;
    float4 col2;
};

#ifdef KLVK_OPENGL
[[vk::binding(7, 0)]] ConstantBuffer<PushConstants> pc;
#else
[[vk::push_constant]] PushConstants pc;
#endif

struct VertexOutput
{
    float4 position : SV_Position;
    [[vk::location(0)]] float4 color : COLOR0;
    [[vk::location(1)]] float2 tex_coord : TEXCOORD0;
};

static const float2 kCorners[6] = {
    float2(-1, -1), float2(1, -1), float2(1, 1),
    float2(-1, -1), float2(1, 1), float2(-1, 1),
};

[shader("vertex")]
#ifdef KLVK_OPENGL
VertexOutput main(Instance instance)
{
    uint vertex_index = klvkVertexID();
#else
VertexOutput main(Instance instance, uint vertex_index : SV_VertexID)
{
#endif
    const float2 unit_corner = kCorners[vertex_index];
    float2 corner = unit_corner * instance.scale;
    const float sine = sin(instance.rotation_radians);
    const float cosine = cos(instance.rotation_radians);
    // mat2(cosine, sine, -sine, cosine) * corner, written out to avoid matrix
    // convention ambiguity: columns are (cosine, sine) and (-sine, cosine).
    corner = float2(cosine * corner.x - sine * corner.y, sine * corner.x + cosine * corner.y);

    const float2 world = instance.translation + corner;
    // world_to_view = mat3(col0.xyz, col1.xyz, col2.xyz); (world_to_view * vec3(world, 1)).xy
    // is exactly this column combination.
    const float2 view_position = pc.col0.xy * world.x + pc.col1.xy * world.y + pc.col2.xy;

    VertexOutput output;
    output.position = float4(view_position, 0.0, 1.0);
    output.color = instance.color;
    // Texture coordinates come from the unrotated unit quad so the whole texture
    // always maps onto the sprite regardless of scale and rotation.
    output.tex_coord = unit_corner * 0.5 + 0.5;
    return output;
}
