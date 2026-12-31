struct VertexOutput
{
    [[vk::location(0)]] float4 col0 : COL0;
    [[vk::location(1)]] float4 col1 : COL1;
    [[vk::location(2)]] float4 col2 : COL2;
    [[vk::location(3)]] float4 color : COLOR0;
    [[vk::location(4)]] uint type : TYPE;
};

[shader("vertex")]
VertexOutput main(VertexOutput input)
{
    return input;
}
