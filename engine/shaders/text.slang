struct VSInput {
    float2 inPosition;
    float2 inUV;
    float4 inColor;
    float2 inLocal;
    float2 inHalfSize;
    float inRadius;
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
    float2 local;
    nointerpolation float2 halfSize;
    nointerpolation float radius;
};

[shader("vertex")]
VSOutput vertMain(VSInput input) {
    VSOutput output;
    // 픽셀 좌표(좌상단 원점) -> NDC
    float2 ndc = input.inPosition / pc.screenSize * 2.0 - 1.0;
    output.pos = float4(ndc, 0.0, 1.0);
    output.uv = input.inUV;
    output.color = input.inColor;
    output.local = input.inLocal;
    output.halfSize = input.inHalfSize;
    output.radius = input.inRadius;
    return output;
}

float sdRoundedBox(float2 p, float2 b, float r) {
    float2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    float coverage = atlas.Sample(vertIn.uv).r;
    if (vertIn.radius >= 0.0) {
        float d = sdRoundedBox(vertIn.local, vertIn.halfSize, vertIn.radius);
        coverage *= saturate(0.5 - d);
    }
    return float4(vertIn.color.rgb, vertIn.color.a * coverage);
}
