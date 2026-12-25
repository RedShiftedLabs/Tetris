cbuffer AtlasEnvParams : register(b0, space3)
{
    float4 u_env : packoffset(c0);
};

Texture2DArray<float4> uWinterAtlas : register(t0, space2);
SamplerState _uWinterAtlas_sampler : register(s0, space2);

static float2 v_uv;
static float v_mode;
static float4 FragColor;
static float4 v_color;
static float2 v_worldPos;

struct SPIRV_Cross_Input
{
    float2 v_uv : TEXCOORD0;
    float4 v_color : TEXCOORD1;
    float v_mode : TEXCOORD2;
    float2 v_worldPos : TEXCOORD3;
};

struct SPIRV_Cross_Output
{
    float4 FragColor : SV_Target0;
};

float mod(float x, float y)
{
    return x - y * floor(x / y);
}

float2 mod(float2 x, float2 y)
{
    return x - y * floor(x / y);
}

float3 mod(float3 x, float3 y)
{
    return x - y * floor(x / y);
}

float4 mod(float4 x, float4 y)
{
    return x - y * floor(x / y);
}

float bayer4x4(float2 texel)
{
    int2 c = int2(mod(texel, 4.0f.xx));
    int b0 = ((c.x & 1) * 2) + (c.y & 1);
    int b1 = (((c.x >> 1) & 1) * 2) + ((c.y >> 1) & 1);
    int _53;
    if (b0 == 0)
    {
        _53 = 0;
    }
    else
    {
        int _59;
        if (b0 == 1)
        {
            _59 = 3;
        }
        else
        {
            _59 = (b0 == 2) ? 2 : 1;
        }
        _53 = _59;
    }
    int hi = _53;
    int _72;
    if (b1 == 0)
    {
        _72 = 0;
    }
    else
    {
        int _78;
        if (b1 == 1)
        {
            _78 = 3;
        }
        else
        {
            _78 = (b1 == 2) ? 2 : 1;
        }
        _72 = _78;
    }
    int lo = _72;
    return float((hi << 2) | lo) / 16.0f;
}

void frag_main()
{
    float4 tex = uWinterAtlas.Sample(_uWinterAtlas_sampler, float3(v_uv, 0.0f));
    if (tex.w < 0.100000001490116119384765625f)
    {
        discard;
    }
    if (v_mode < (-0.5f))
    {
        FragColor = float4(v_color.xyz, tex.w * v_color.w);
        return;
    }
    float4 attr = uWinterAtlas.Sample(_uWinterAtlas_sampler, float3(v_uv, 1.0f));
    float2 atlasSz = max(u_env.xy, 1.0f.xx);
    float2 texel = floor(v_uv * atlasSz);
    float timeSec = u_env.z;
    float lightBlend = clamp(u_env.w, 0.0f, 1.0f);
    float2 param = texel;
    float dither = bayer4x4(param) - 0.5f;
    float3 shadowTint = lerp(float3(0.100000001490116119384765625f, 0.14000000059604644775390625f, 0.3400000035762786865234375f), float3(0.37999999523162841796875f, 0.519999980926513671875f, 0.800000011920928955078125f), lightBlend.xxx);
    float3 rimTint = lerp(float3(1.0f, 0.939999997615814208984375f, 0.819999992847442626953125f), 1.0f.xxx, lightBlend.xxx);
    float shadeVal = attr.z;
    float toneVal = attr.y;
    float litStep = step(0.4199999868869781494140625f, shadeVal + (dither * 0.14000000059604644775390625f));
    float rimStep = step(0.7799999713897705078125f, toneVal + (dither * 0.100000001490116119384765625f));
    float3 rgb = tex.xyz;
    if (attr.w > 0.100000001490116119384765625f)
    {
        rgb = lerp(lerp(rgb, shadowTint, 0.17000000178813934326171875f.xxx), rgb, litStep.xxx);
        rgb = lerp(rgb, rimTint, ((rimStep * 0.10999999940395355224609375f) * (1.0f - attr.x)).xxx);
        float glintWave = sin(((timeSec * 1.4500000476837158203125f) - (v_worldPos.x * 0.01200000010430812835693359375f)) + (v_worldPos.y * 0.01600000075995922088623046875f));
        float glint = (smoothstep(0.89999997615814208984375f, 0.9900000095367431640625f, glintWave) * step(0.839999973773956298828125f, toneVal)) * (1.0f - attr.x);
        rgb += (lerp(float3(0.180000007152557373046875f, 0.23999999463558197021484375f, 0.319999992847442626953125f), float3(0.119999997317790985107421875f, 0.1599999964237213134765625f, 0.2199999988079071044921875f), lightBlend.xxx) * glint);
    }
    if (attr.x > 0.0500000007450580596923828125f)
    {
        float worldPhase = (v_worldPos.x * 0.0309999994933605194091796875f) + (v_worldPos.y * 0.02300000004470348358154296875f);
        float texPhase = (texel.x * 0.790000021457672119140625f) + (texel.y * 0.569999992847442626953125f);
        float twinkle = 0.819999992847442626953125f + (0.180000007152557373046875f * sin(((timeSec * 4.0f) + worldPhase) + texPhase));
        float hdrLift = 1.2799999713897705078125f + (clamp(v_mode, 0.0f, 2.5f) * 0.4199999868869781494140625f);
        float3 emissive = tex.xyz * (hdrLift * twinkle);
        rgb = lerp(rgb, emissive, clamp(attr.x, 0.0f, 1.0f).xxx);
    }
    FragColor = float4(rgb * v_color.xyz, tex.w * v_color.w);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    v_uv = stage_input.v_uv;
    v_mode = stage_input.v_mode;
    v_color = stage_input.v_color;
    v_worldPos = stage_input.v_worldPos;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
