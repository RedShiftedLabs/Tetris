static float2 v_local;
static float4 v_seed;
static float4 FragColor;
static float4 v_color;

struct SPIRV_Cross_Input
{
    float2 v_local : TEXCOORD0;
    float4 v_color : TEXCOORD1;
    float4 v_seed : TEXCOORD2;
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

float sdSegment(float2 p, float2 a, float2 b)
{
    float2 pa = p - a;
    float2 ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 9.9999997473787516355514526367188e-06f), 0.0f, 1.0f);
    return length(pa - (ba * h));
}

void frag_main()
{
    float r = length(v_local);
    if (r > 1.14999997615814208984375f)
    {
        discard;
    }
    float cType = v_seed.z;
    if (cType > 1.5f)
    {
        float soft = exp(((-r) * r) * 3.400000095367431640625f) * (1.0f - smoothstep(0.64999997615814208984375f, 1.10000002384185791015625f, r));
        FragColor = float4(v_color.xyz, v_color.w * soft);
        return;
    }
    float angle = atan2(v_local.y, v_local.x);
    float folded = abs(mod(angle + 0.52359879016876220703125f, 1.0471975803375244140625f) - 0.52359879016876220703125f);
    float2 p = float2(cos(folded), sin(folded)) * r;
    float2 param = p;
    float2 param_1 = 0.0f.xx;
    float2 param_2 = float2(0.920000016689300537109375f, 0.0f);
    float d = sdSegment(param, param_1, param_2);
    float strokeW = lerp(0.04500000178813934326171875f, 0.0280000008642673492431640625f, clamp(v_seed.y * 0.25f, 0.0f, 1.0f));
    if (cType < 0.5f)
    {
        int branches = int(clamp(v_seed.y, 1.0f, 4.0f));
        for (int i = 1; i <= 4; i++)
        {
            if (i > branches)
            {
                break;
            }
            float t = 0.23999999463558197021484375f + (float(i) * 0.16500000655651092529296875f);
            float len = 0.3400000035762786865234375f * (1.08000004291534423828125f - (t * 0.7200000286102294921875f));
            float2 root = float2(t, 0.0f);
            float2 tip = root + float2(len * 0.519999980926513671875f, len * 0.85399997234344482421875f);
            float2 param_3 = p;
            float2 param_4 = root;
            float2 param_5 = tip;
            d = min(d, sdSegment(param_3, param_4, param_5));
        }
        float hexR = max(p.x, (p.x * 0.5f) + (p.y * 0.866025388240814208984375f));
        d = min(d, hexR - 0.17000000178813934326171875f);
    }
    else
    {
        float hexOuter = max(p.x, (p.x * 0.5f) + (p.y * 0.866025388240814208984375f)) - 0.680000007152557373046875f;
        float hexInner = abs(max(p.x, (p.x * 0.5f) + (p.y * 0.866025388240814208984375f)) - 0.37999999523162841796875f);
        d = min(d, max(hexOuter, (-hexInner) + 0.02999999932944774627685546875f));
        float2 param_6 = p;
        float2 param_7 = float2(0.449999988079071044921875f, 0.0f);
        float2 param_8 = float2(0.939999997615814208984375f, 0.0f);
        d = min(d, sdSegment(param_6, param_7, param_8));
    }
    float crystalAlpha = 1.0f - smoothstep(strokeW * 0.550000011920928955078125f, strokeW * 1.4500000476837158203125f, d);
    float coreGlow = exp(((-r) * r) * 5.0f) * 0.4199999868869781494140625f;
    float edgeHighlight = smoothstep(0.0f, 0.039999999105930328369140625f, strokeW - d) * 0.1599999964237213134765625f;
    float shimmer = v_seed.w;
    float3 col = lerp(v_color.xyz, float3(1.0f, 0.87999999523162841796875f, 0.449999988079071044921875f), (shimmer * 0.64999997615814208984375f).xxx) + edgeHighlight.xxx;
    float alpha = clamp(crystalAlpha + coreGlow, 0.0f, 1.0f) * (1.0f - smoothstep(0.87999999523162841796875f, 1.12000000476837158203125f, r));
    FragColor = float4(col, v_color.w * alpha);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    v_local = stage_input.v_local;
    v_seed = stage_input.v_seed;
    v_color = stage_input.v_color;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
