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

struct FragmentInput
{
    [[vk::location(0)]] float3 world_normal : NORMAL;
    [[vk::location(1)]] float3 world_position : POSITION;
};

[shader("fragment")]
float4 main(FragmentInput input): SV_Target
{
    const float3 normal = normalize(input.world_normal);
    const float3 light_direction = normalize(scene.light_position.xyz - input.world_position);
    const float diffuse_strength = max(dot(normal, light_direction), 0.0);

    const float3 view_direction = normalize(scene.view_position.xyz - input.world_position);
    const float3 reflection_direction = reflect(-light_direction, normal);
    const float highlight = pow(max(dot(view_direction, reflection_direction), 0.0), 64.0);

    float lighting = scene.ambient + diffuse_strength;
    lighting += scene.specular * highlight;
    return float4(lighting.xxx, 1.0) * scene.object_color;
}
