cbuffer SaveIconParams : register(b0, space3)
{
    float4 u_primary : packoffset(c0);
    float4 u_secondary : packoffset(c1);
    float4 u_flags : packoffset(c2);
};


static float2 v_uv;
static float4 FragColor;

struct SPIRV_Cross_Input
{
    float2 v_uv : TEXCOORD0;
};

struct SPIRV_Cross_Output
{
    float4 FragColor : SV_Target0;
};

float sdRoundBox(float2 p, float2 b, float r)
{
    float2 q = (abs(p) - b) + r.xx;
    return (length(max(q, 0.0f.xx)) + min(max(q.x, q.y), 0.0f)) - r;
}

void frag_main()
{
    float small = step(0.5f, u_flags.x);
    float2 p = v_uv - float2(0.5f, 0.5099999904632568359375f);
    float2 docHalf = float2(0.3549999892711639404296875f, 0.425000011920928955078125f);
    float docRadius = lerp(0.056000001728534698486328125f, 0.0719999969005584716796875f, small);
    float foldSum = 0.560000002384185791015625f;
    float2 param = p;
    float2 param_1 = docHalf;
    float param_2 = docRadius;
    float dBox = sdRoundBox(param, param_1, param_2);
    float dCutPlane = ((p.x + p.y) - foldSum) * 0.707106769084930419921875f;
    float dDoc = max(dBox, dCutPlane);
    float2 flapMin = float2(docHalf.x - ((docHalf.x + docHalf.y) - foldSum), docHalf.y - ((docHalf.x + docHalf.y) - foldSum));
    float flapRadius = 0.0280000008642673492431640625f;
    float dFlapCorner = length(max((flapMin + flapRadius.xx) - p, 0.0f.xx)) - flapRadius;
    float dFlap = max(max(dFlapCorner, dCutPlane), dBox);
    float2 pShadow = p - float2(0.0f, -0.02199999988079071044921875f);
    float2 param_3 = pShadow;
    float2 param_4 = docHalf;
    float param_5 = docRadius;
    float dShadowDoc = max(sdRoundBox(param_3, param_4, param_5), ((pShadow.x + pShadow.y) - foldSum) * 0.707106769084930419921875f);
    float outerShadow = (exp((-max(dShadowDoc, 0.0f)) * 64.0f) * 0.4199999868869781494140625f) * smoothstep(0.085000000894069671630859375f, 0.0f, max(dShadowDoc, 0.0f));
    float3 glowTint = lerp(u_primary.xyz, u_secondary.xyz, clamp((v_uv.x * 0.64999997615814208984375f) + (v_uv.y * 0.3499999940395355224609375f), 0.0f, 1.0f).xxx);
    float3 bg = lerp(float3(0.0419999994337558746337890625f, 0.0379999987781047821044921875f, 0.108000002801418304443359375f), float3(0.115000002086162567138671875f, 0.097999997437000274658203125f, 0.22800000011920928955078125f), clamp((v_uv.y * 0.75f) + (v_uv.x * 0.25f), 0.0f, 1.0f).xxx);
    bg += (u_primary.xyz * (0.14000000059604644775390625f * exp((-dot(p - float2(-0.180000007152557373046875f, -0.2199999988079071044921875f), p - float2(-0.180000007152557373046875f, -0.2199999988079071044921875f))) * 4.5f)));
    bg += (u_secondary.xyz * (0.180000007152557373046875f * exp((-dot(p - float2(0.14000000059604644775390625f, 0.2199999988079071044921875f), p - float2(0.14000000059604644775390625f, 0.2199999988079071044921875f))) * 4.0f)));
    float2 gridHalf = float2(0.2599999904632568359375f, 0.24500000476837158203125f);
    float2 param_6 = p - float2(0.0f, -0.0350000001490116119384765625f);
    float2 param_7 = gridHalf;
    float param_8 = 0.0320000015199184417724609375f;
    float dWindow = sdRoundBox(param_6, param_7, param_8);
    float inWindow = 1.0f - smoothstep(-0.0040000001899898052215576171875f, 0.0040000001899898052215576171875f, dWindow);
    bg = lerp(bg, bg * 0.579999983310699462890625f, (inWindow * 0.75f).xxx);
    float2 cellUv = frac((p - float2(0.0f, -0.0350000001490116119384765625f)) * 12.0f) - 0.5f.xx;
    float gridLine = 1.0f - smoothstep(0.4099999964237213134765625f, 0.4699999988079071044921875f, max(abs(cellUv.x), abs(cellUv.y)));
    float gridMask = (inWindow * (1.0f - gridLine)) * (1.0f - small);
    bg += ((lerp(u_secondary.xyz, float3(0.2599999904632568359375f, 0.23999999463558197021484375f, 0.439999997615814208984375f), 0.550000011920928955078125f.xxx) * gridMask) * 0.23999999463558197021484375f);
    float winStroke = 1.0f - smoothstep(0.0f, 0.006000000052154064178466796875f, abs(dWindow));
    bg += ((lerp(u_primary.xyz, u_secondary.xyz, 0.5f.xxx) * winStroke) * 0.3499999940395355224609375f);
    float sheen = exp(-pow((((p.x * 0.800000011920928955078125f) + (p.y * 0.550000011920928955078125f)) - 0.0500000007450580596923828125f) * 6.5f, 2.0f));
    bg += ((float3(0.85000002384185791015625f, 0.89999997615814208984375f, 1.0f) * sheen) * 0.064999997615814208984375f);
    float2 param_9 = p - float2(-0.185000002384185791015625f, 0.314999997615814208984375f);
    float2 param_10 = float2(0.07500000298023223876953125f, 0.01600000075995922088623046875f);
    float param_11 = 0.00999999977648258209228515625f;
    float dBarA = sdRoundBox(param_9, param_10, param_11);
    float2 param_12 = p - float2(-0.20499999821186065673828125f, 0.26499998569488525390625f);
    float2 param_13 = float2(0.054999999701976776123046875f, 0.01200000010430812835693359375f);
    float param_14 = 0.008000000379979610443115234375f;
    float dBarB = sdRoundBox(param_12, param_13, param_14);
    float barAMask = 1.0f - smoothstep(-0.0030000000260770320892333984375f, 0.0030000000260770320892333984375f, dBarA);
    float barBMask = 1.0f - smoothstep(-0.0030000000260770320892333984375f, 0.0030000000260770320892333984375f, dBarB);
    bg = lerp(bg, u_primary.xyz * 1.14999997615814208984375f, (barAMask * 0.920000016689300537109375f).xxx);
    bg = lerp(bg, u_secondary.xyz * 1.0499999523162841796875f, (barBMask * 0.819999992847442626953125f).xxx);
    float borderThickness = lerp(0.014999999664723873138427734375f, 0.0240000002086162567138671875f, small);
    float borderMask = 1.0f - smoothstep(borderThickness * 0.449999988079071044921875f, borderThickness, -dDoc);
    bg = lerp(bg, lerp(glowTint, 0.980000019073486328125f.xxx, 0.2199999988079071044921875f.xxx), (borderMask * 0.87999999523162841796875f).xxx);
    float2 flapShadowOff = p - float2(-0.02199999988079071044921875f, -0.026000000536441802978515625f);
    float dFlapShadow = max(length(max((flapMin + flapRadius.xx) - flapShadowOff, 0.0f.xx)) - flapRadius, ((flapShadowOff.x + flapShadowOff.y) - foldSum) * 0.707106769084930419921875f);
    float creaseShadow = 1.0f - smoothstep(-0.00999999977648258209228515625f, 0.04500000178813934326171875f, dFlapShadow);
    bg *= lerp(1.0f, 0.4199999868869781494140625f, creaseShadow);
    float flapAlpha = 1.0f - smoothstep(-0.0040000001899898052215576171875f, 0.0040000001899898052215576171875f, dFlap);
    float3 flapColor = lerp(float3(0.180000007152557373046875f, 0.17000000178813934326171875f, 0.3400000035762786865234375f), lerp(u_secondary.xyz, float3(0.959999978542327880859375f, 0.959999978542327880859375f, 1.0f), 0.37999999523162841796875f.xxx), clamp(((p.x + p.y) - 0.3400000035762786865234375f) * 3.7999999523162841796875f, 0.0f, 1.0f).xxx);
    float flapRim = 1.0f - smoothstep(0.006000000052154064178466796875f, 0.0130000002682209014892578125f, -dFlap);
    flapColor = lerp(flapColor, float3(0.980000019073486328125f, 0.9700000286102294921875f, 1.0f), (flapRim * 0.550000011920928955078125f).xxx);
    float3 docColor = lerp(bg, flapColor, flapAlpha.xxx);
    float docAlpha = 1.0f - smoothstep(-0.0040000001899898052215576171875f, 0.0040000001899898052215576171875f, dDoc);
    float3 extColor = float3(0.014999999664723873138427734375f, 0.01200000010430812835693359375f, 0.0350000001490116119384765625f);
    float extAlpha = clamp(outerShadow, 0.0f, 1.0f);
    float3 outRgb = lerp(extColor, docColor, docAlpha.xxx);
    float outAlpha = clamp(docAlpha + (extAlpha * (1.0f - docAlpha)), 0.0f, 1.0f);
    FragColor = float4(outRgb, outAlpha);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    v_uv = stage_input.v_uv;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
