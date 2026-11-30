struct VSInput {
    float2 inPosition;
    float2 inUV;
    float4 inColor;
    float2 inLocal;
    float2 inHalfSize;
    float inRadius;
    float inStrokeWidth;
    float4 inStrokeColor;
    float2 inImageUV;
};

struct PushConstants {
    float2 screenSize;
};
[[vk::push_constant]] ConstantBuffer<PushConstants> pc;

[[vk::binding(0, 0)]] Sampler2D atlas;
// 이미지가 아니면 흰 1x1
[[vk::binding(0, 1)]] Sampler2D picture;

struct VSOutput {
    float4 pos : SV_Position;
    float2 uv;
    float4 color;
    float2 local;
    nointerpolation float2 halfSize;
    nointerpolation float radius;
    nointerpolation float strokeWidth;
    nointerpolation float4 strokeColor;
    float2 imageUV;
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
    output.strokeWidth = input.inStrokeWidth;
    output.strokeColor = input.inStrokeColor;
    output.imageUV = input.inImageUV;
    return output;
}

float sdRoundedBox(float2 p, float2 b, float r) {
    float2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    float coverage = atlas.Sample(vertIn.uv).r;
    float4 fill = vertIn.color * picture.Sample(vertIn.imageUV);
    if (vertIn.radius < 0.0)
        return float4(fill.rgb, fill.a * coverage);

    float d = sdRoundedBox(vertIn.local, vertIn.halfSize, vertIn.radius);
    float inner = saturate(0.5 - d);
    float fillA = fill.a * coverage * inner;
    if (vertIn.strokeWidth <= 0.0)
        return float4(fill.rgb, fillA);

    // 테두리는 바깥쪽 고리. 채움과 겹치지 않음
    float outer = saturate(0.5 - (d - vertIn.strokeWidth));
    float strokeA = vertIn.strokeColor.a * (outer - inner);
    float a = fillA + strokeA;
    if (a <= 0.0)
        return float4(0.0, 0.0, 0.0, 0.0);
    float3 rgb = (fill.rgb * fillA + vertIn.strokeColor.rgb * strokeA) / a;
    return float4(rgb, a);
}
