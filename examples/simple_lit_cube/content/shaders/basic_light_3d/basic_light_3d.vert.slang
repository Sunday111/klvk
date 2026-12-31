struct Scene
{
    float4x4 view_projection;
    float4 view_position;
    float4 light_position;
    float4 object_color;
    float ambient;
    float specular;
};

#ifdef KLVK_OPENGL
[[vk::binding(7, 0)]] ConstantBuffer<Scene> scene;
#else
[[vk::push_constant]] Scene scene;
#endif

struct VertexInput
{
    [[vk::location(0)]] float3 position;
    [[vk::location(1)]] float3 normal;
    [[vk::location(2)]] float4 col0;
    [[vk::location(3)]] float4 col1;
    [[vk::location(4)]] float4 col2;
    [[vk::location(5)]] float4 col3;
};

struct VertexOutput
{
    float4 position : SV_Position;
    [[vk::location(0)]] float3 world_normal : NORMAL;
    [[vk::location(1)]] float3 world_position : POSITION;
};

[shader("vertex")]
VertexOutput main(VertexInput input)
{
    const float4 position_world = input.col0 * input.position.x + input.col1 * input.position.y + input.col2 * input.position.z + input.col3;

    VertexOutput output;
    output.position = mul(scene.view_projection, position_world);
    output.world_position = position_world.xyz;
    output.world_normal = normalize(input.col0.xyz * input.normal.x + input.col1.xyz * input.normal.y + input.col2.xyz * input.normal.z);
    return output;
}
