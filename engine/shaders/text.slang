struct VSInput {
    float2 inPosition;
    float2 inUV;
    float4 inColor;
};

struct PushConstants {
    float2 screenSize;
};
[[vk::push_constant]] ConstantBuffer<PushConstants> pc;

[[vk::binding(0, 0)]] Sampler2D atlas;

struct VSOutput {
    float4 pos : SV_Position;
    float2 uv;
    float4 color;
};

[shader("vertex")]
VSOutput vertMain(VSInput input) {
    VSOutput output;
    // 픽셀 좌표(좌상단 원점) -> NDC
    float2 ndc = input.inPosition / pc.screenSize * 2.0 - 1.0;
    output.pos = float4(ndc, 0.0, 1.0);
    output.uv = input.inUV;
    output.color = input.inColor;
    return output;
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    float coverage = atlas.Sample(vertIn.uv).r;
    return float4(vertIn.color.rgb, vertIn.color.a * coverage);
}
