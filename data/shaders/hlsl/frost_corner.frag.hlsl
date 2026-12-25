cbuffer FrostParams : register(b0, space3)
{
    float4 u_viewTime : packoffset(c0);
    float4 u_style : packoffset(c1);
};


static float4 gl_FragCoord;
static float2 v_uv;
static float4 FragColor;

struct SPIRV_Cross_Input
{
    float2 v_uv : TEXCOORD0;
    float4 gl_FragCoord : SV_Position;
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

float hash21(float2 p)
{
    float3 q = frac(p.xyx * float3(0.103100001811981201171875f, 0.10300000011920928955078125f, 0.097300000488758087158203125f));
    q += dot(q, q.yzx + 33.3300018310546875f.xxx).xxx;
    return frac((q.x + q.y) * q.z);
}

float smoothNoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u2 = (f * f) * (3.0f.xx - (f * 2.0f));
    float2 param = i;
    float a = hash21(param);
    float2 param_1 = i + float2(1.0f, 0.0f);
    float b = hash21(param_1);
    float2 param_2 = i + float2(0.0f, 1.0f);
    float c = hash21(param_2);
    float2 param_3 = i + 1.0f.xx;
    float d = hash21(param_3);
    return lerp(lerp(a, b, u2.x), lerp(c, d, u2.x), u2.y);
}

float fbmSmooth(inout float2 p)
{
    float v = 0.0f;
    float amp = 0.5f;
    float2x2 rot = float2x2(float2(0.800000011920928955078125f, -0.60000002384185791015625f), float2(0.60000002384185791015625f, 0.800000011920928955078125f));
    for (int k = 0; k < 4; k++)
    {
        float2 param = p;
        v += (amp * smoothNoise(param));
        p = (mul(p, rot) * 2.03999996185302734375f) + float2(13.69999980926513671875f, 9.19999980926513671875f);
        amp *= 0.5f;
    }
    return v;
}

float bayer4x4(float2 px)
{
    int2 c = int2(mod(px, 4.0f.xx));
    int b0 = ((c.x & 1) * 2) + (c.y & 1);
    int b1 = (((c.x >> 1) & 1) * 2) + ((c.y >> 1) & 1);
    int _196;
    if (b0 == 0)
    {
        _196 = 0;
    }
    else
    {
        int _202;
        if (b0 == 1)
        {
            _202 = 3;
        }
        else
        {
            _202 = (b0 == 2) ? 2 : 1;
        }
        _196 = _202;
    }
    int hi = _196;
    int _215;
    if (b1 == 0)
    {
        _215 = 0;
    }
    else
    {
        int _221;
        if (b1 == 1)
        {
            _221 = 3;
        }
        else
        {
            _221 = (b1 == 2) ? 2 : 1;
        }
        _215 = _221;
    }
    int lo = _215;
    return float((hi << 2) | lo) / 16.0f;
}

void frag_main()
{
    float intensity = clamp(u_style.x, 0.0f, 1.2000000476837158203125f);
    if (intensity <= 0.004999999888241291046142578125f)
    {
        discard;
    }
    float w = max(1.0f, u_viewTime.x);
    float h = max(1.0f, u_viewTime.y);
    float aspect = w / h;
    float2 edge = min(v_uv, 1.0f.xx - v_uv);
    float minEdge = min(edge.x * aspect, edge.y);
    float cornerDist = length(float2(edge.x * aspect, edge.y));
    if ((minEdge > 0.064999997615814208984375f) && (cornerDist > 0.189999997615814208984375f))
    {
        discard;
    }
    float t = u_viewTime.z;
    float lightBlend = clamp(u_viewTime.w, 0.0f, 1.0f);
    float2 flowP = float2(v_uv.x * aspect, v_uv.y) * 9.5f;
    float2 param = flowP;
    float _323 = fbmSmooth(param);
    float n1 = _323;
    float2 param_1 = (flowP * 2.2999999523162841796875f) + float2(n1 * 1.39999997615814208984375f, (-n1) * 1.2000000476837158203125f);
    float _337 = fbmSmooth(param_1);
    float n2 = _337;
    float wisp = pow(clamp(1.0f - abs((n2 * 2.0f) - 1.0f), 0.0f, 1.0f), 3.0f);
    float rimBand = exp((-minEdge) * 62.0f);
    float cornerGlow = exp((-cornerDist) * 19.0f) * (0.449999988079071044921875f + (0.550000011920928955078125f * n1));
    float crystalFiligree = wisp * ((0.550000011920928955078125f * exp((-cornerDist) * 12.0f)) + (0.449999988079071044921875f * exp((-minEdge) * 38.0f)));
    float rawA = (((rimBand * 0.2199999988079071044921875f) + (cornerGlow * 0.180000007152557373046875f)) + (crystalFiligree * 0.2599999904632568359375f)) * intensity;
    float2 param_2 = floor(gl_FragCoord.xy * 0.5f);
    float dither = (bayer4x4(param_2) - 0.5f) * 0.039999999105930328369140625f;
    float a = clamp(rawA + dither, 0.0f, 0.3400000035762786865234375f);
    if (a <= 0.0040000001899898052215576171875f)
    {
        discard;
    }
    float sparkle = (sin((((t * 1.10000002384185791015625f) + (flowP.x * 2.2000000476837158203125f)) + (flowP.y * 1.89999997615814208984375f)) + (n1 * 4.0f)) * 0.5f) + 0.5f;
    float3 iceCyan = lerp(float3(0.560000002384185791015625f, 0.839999973773956298828125f, 1.0f), float3(0.949999988079071044921875f, 0.9900000095367431640625f, 1.0f), clamp((crystalFiligree * 1.2000000476837158203125f) + (sparkle * 0.25f), 0.0f, 1.0f).xxx);
    float3 lightFrost = float3(0.8190000057220458984375f, 0.895500004291534423828125f, 0.97899997234344482421875f);
    float3 col = lerp(iceCyan, lightFrost, lightBlend.xxx);
    float bottomGlow = ((1.0f - smoothstep(0.0f, 0.180000007152557373046875f, v_uv.y)) * (1.0f - lightBlend)) * u_style.y;
    col = lerp(col, float3(1.0f, 0.839999973773956298828125f, 0.560000002384185791015625f), (bottomGlow * 0.1599999964237213134765625f).xxx);
    FragColor = float4(col, a);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    gl_FragCoord = stage_input.gl_FragCoord;
    gl_FragCoord.w = 1.0 / gl_FragCoord.w;
    v_uv = stage_input.v_uv;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
