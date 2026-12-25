static float4 v_params;
static float2 v_localPos;
static float2 v_size;
static float4 v_color;
static float4 v_borderColor;
static float v_topFrac;
static float2 v_uv;
static float4 FragColor;

struct SPIRV_Cross_Input
{
    float2 v_localPos : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
    float v_topFrac : TEXCOORD2;
    float4 v_color : TEXCOORD3;
    float4 v_borderColor : TEXCOORD4;
    float2 v_size : TEXCOORD5;
    float4 v_params : TEXCOORD6;
};

struct SPIRV_Cross_Output
{
    float4 FragColor : SV_Target0;
};

float sdRoundedBox(float2 p, float2 b, float r)
{
    float2 q = (abs(p) - b) + r.xx;
    return (min(max(q.x, q.y), 0.0f) + length(max(q, 0.0f.xx))) - r;
}

void frag_main()
{
    float cornerRadius = v_params.x;
    float borderWidth = v_params.y;
    float sheen = v_params.z;
    float sheenPhase = v_params.w;
    float2 p = v_localPos * v_size;
    float2 halfSize = v_size * 0.5f;
    float2 param = p;
    float2 param_1 = halfSize;
    float param_2 = cornerRadius;
    float _distance = sdRoundedBox(param, param_1, param_2);
    float smoothness = 0.699999988079071044921875f;
    float alpha = 1.0f - smoothstep(-smoothness, smoothness, _distance);
    float borderDistance = _distance + borderWidth;
    float borderAlpha = 1.0f - smoothstep(-smoothness, smoothness, borderDistance);
    float4 baseFill = v_color;
    float4 baseBorder = v_borderColor;
    if (borderWidth > 0.0f)
    {
        float gradT = smoothstep(0.0f, 1.0f, v_topFrac);
        float4 _118 = baseFill;
        float4 _122 = baseFill;
        float3 _132 = lerp(_118.xyz * 0.87999999523162841796875f, lerp(_122.xyz, float3(0.980000019073486328125f, 0.9700000286102294921875f, 1.0f), 0.0599999986588954925537109375f.xxx), gradT.xxx);
        baseFill.x = _132.x;
        baseFill.y = _132.y;
        baseFill.z = _132.z;
        float4 _139 = baseBorder;
        float3 _148 = lerp(_139.xyz, 1.0f.xxx, ((0.1599999964237213134765625f * gradT) * gradT).xxx);
        baseBorder.x = _148.x;
        baseBorder.y = _148.y;
        baseBorder.z = _148.z;
    }
    float4 finalColor = lerp(baseBorder, baseFill, borderAlpha.xxxx);
    if (borderWidth > 0.0f)
    {
        float innerMask = borderAlpha * smoothstep((-borderWidth) - 2.400000095367431640625f, (-borderWidth) - 0.3499999940395355224609375f, _distance);
        float topMask = smoothstep(0.579999983310699462890625f, 0.980000019073486328125f, v_topFrac);
        float4 _182 = finalColor;
        float3 _190 = lerp(_182.xyz, 1.0f.xxx, ((0.180000007152557373046875f * innerMask) * topMask).xxx);
        finalColor.x = _190.x;
        finalColor.y = _190.y;
        finalColor.z = _190.z;
        if (sheen > 0.001000000047497451305389404296875f)
        {
            float2 d = v_uv - 0.5f.xx;
            float radialGlow = exp((-dot(d, d)) * 4.5f);
            float4 _215 = finalColor;
            float3 _225 = lerp(_215.xyz, 1.0f.xxx, (((0.07999999821186065673828125f * sheen) * radialGlow) * borderAlpha).xxx);
            finalColor.x = _225.x;
            finalColor.y = _225.y;
            finalColor.z = _225.z;
            float sweepPos = lerp(-0.3499999940395355224609375f, 1.35000002384185791015625f, clamp(sheenPhase, 0.0f, 1.0f));
            float diag = (v_uv.x * 0.800000011920928955078125f) + ((1.0f - v_topFrac) * 0.20000000298023223876953125f);
            float band = exp(-pow((diag - sweepPos) * 7.5f, 2.0f));
            float4 _266 = finalColor;
            float3 _268 = _266.xyz + (1.0f.xxx * (((0.14000000059604644775390625f * sheen) * band) * borderAlpha));
            finalColor.x = _268.x;
            finalColor.y = _268.y;
            finalColor.z = _268.z;
        }
    }
    FragColor = float4(finalColor.xyz, finalColor.w * alpha);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    v_params = stage_input.v_params;
    v_localPos = stage_input.v_localPos;
    v_size = stage_input.v_size;
    v_color = stage_input.v_color;
    v_borderColor = stage_input.v_borderColor;
    v_topFrac = stage_input.v_topFrac;
    v_uv = stage_input.v_uv;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
