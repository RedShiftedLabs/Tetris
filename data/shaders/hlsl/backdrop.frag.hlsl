cbuffer BackdropParams : register(b0, space3)
{
    float4 u_blue : packoffset(c0);
    float4 u_violet : packoffset(c1);
    float4 u_viewTime : packoffset(c2);
    float4 u_modeParams : packoffset(c3);
};

Texture2D<float4> starTable : register(t0, space2);
SamplerState _starTable_sampler : register(s0, space2);

static float2 v_uv;
static float4 color;

struct SPIRV_Cross_Input
{
    float2 v_uv : TEXCOORD0;
};

struct SPIRV_Cross_Output
{
    float4 color : SV_Target0;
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

uint2 spvTextureSize(Texture2D<float4> Tex, uint Level, out uint Param)
{
    uint2 ret;
    Tex.GetDimensions(Level, ret.x, ret.y, Param);
    return ret;
}

float lightFalloff(float2 d)
{
    return exp(-dot(d, d));
}

float hash(float2 p)
{
    float3 q = frac(p.xyx * float3(0.103100001811981201171875f, 0.10300000011920928955078125f, 0.097300000488758087158203125f));
    q += dot(q, q.yzx + 33.3300018310546875f.xxx).xxx;
    return frac((q.x + q.y) * q.z);
}

float2 starCenter(float2 id)
{
    float2 param = id + 7.0f.xx;
    float2 param_1 = id + 19.0f.xx;
    return 0.1500000059604644775390625f.xx + (float2(hash(param), hash(param_1)) * 0.699999988079071044921875f);
}

float4 starData(float2 id)
{
    float2 param = id;
    float2 param_1 = id;
    float2 param_2 = id + 4.0f.xx;
    return float4(hash(param), starCenter(param_1), hash(param_2));
}

void frag_main()
{
    float2 size = u_viewTime.xy;
    float time = u_viewTime.z;
    float lightBlend = clamp(u_viewTime.w, 0.0f, 1.0f);
    bool menu = u_modeParams.x > 0.5f;
    float intensity = u_modeParams.y;
    float danger = u_modeParams.z;
    bool kingArena = u_modeParams.w > 0.5f;
    float2 uv = v_uv;
    float2 pixel = floor(uv * size);
    float unit = max(0.699999988079071044921875f, min(size.x, size.y) / 800.0f);
    float wing = smoothstep(0.07999999821186065673828125f, 0.4799999892711639404296875f, abs(uv.x - 0.5f));
    bool3 _182 = kingArena.xxx;
    float3 darkSky = float3(_182.x ? float3(0.0419999994337558746337890625f, 0.017999999225139617919921875f, 0.05200000107288360595703125f).x : float3(0.0280000008642673492431640625f, 0.0240000002086162567138671875f, 0.07400000095367431640625f).x, _182.y ? float3(0.0419999994337558746337890625f, 0.017999999225139617919921875f, 0.05200000107288360595703125f).y : float3(0.0280000008642673492431640625f, 0.0240000002086162567138671875f, 0.07400000095367431640625f).y, _182.z ? float3(0.0419999994337558746337890625f, 0.017999999225139617919921875f, 0.05200000107288360595703125f).z : float3(0.0280000008642673492431640625f, 0.0240000002086162567138671875f, 0.07400000095367431640625f).z);
    float3 _186;
    if (kingArena)
    {
        _186 = float3(0.882000029087066650390625f, 0.87349998950958251953125f, 0.9110000133514404296875f);
    }
    else
    {
        _186 = lerp(float3(0.800000011920928955078125f, 0.87999999523162841796875f, 0.980000019073486328125f), float3(0.930000007152557373046875f, 0.959999978542327880859375f, 1.0f), clamp(uv.y, 0.0f, 1.0f).xxx);
    }
    float3 lightSky = _186;
    float3 sky = lerp(darkSky, lightSky, lightBlend.xxx);
    float3 accentA = u_blue.xyz;
    float3 accentB = u_violet.xyz;
    if (!menu)
    {
        accentA = lerp(u_blue.xyz, float3(0.949999988079071044921875f, 0.560000002384185791015625f, 0.180000007152557373046875f), smoothstep(0.25f, 0.7200000286102294921875f, intensity).xxx);
        accentB = lerp(u_violet.xyz, float3(0.930000007152557373046875f, 0.14000000059604644775390625f, 0.4000000059604644775390625f), smoothstep(0.3499999940395355224609375f, 1.0f, max(intensity, danger)).xxx);
        if (kingArena)
        {
            accentA = float3(1.0f, 0.7599999904632568359375f, 0.180000007152557373046875f);
            accentB = float3(0.89999997615814208984375f, 0.119999997317790985107421875f, 0.300000011920928955078125f);
        }
    }
    float2 param = (uv - float2(0.3499999940395355224609375f, 0.64999997615814208984375f)) * float2(2.7999999523162841796875f, 2.5f);
    float2 param_1 = (uv - float2(0.75f, 0.560000002384185791015625f)) * float2(3.0f, 2.7000000476837158203125f);
    float3 aura = (accentA * lightFalloff(param)) + (accentB * lightFalloff(param_1));
    float auraSign = lerp(1.0f, -0.3499999940395355224609375f, lightBlend);
    float _294;
    if (menu)
    {
        _294 = 0.1599999964237213134765625f;
    }
    else
    {
        _294 = 0.07500000298023223876953125f + (0.04500000178813934326171875f * intensity);
    }
    sky += ((aura * _294) * auraSign);
    if (!menu)
    {
        float waveA = sin(((uv.x * 5.19999980926513671875f) + (time * 0.319999992847442626953125f)) + cos((uv.y * 3.099999904632568359375f) - (time * 0.180000007152557373046875f)));
        float waveB = cos(((uv.x * 7.80000019073486328125f) - (time * 0.23999999463558197021484375f)) + sin((uv.y * 4.400000095367431640625f) + (time * 0.14000000059604644775390625f)));
        float aurora = (smoothstep(0.0f, 1.0f, (0.5f + (0.300000011920928955078125f * waveA)) + (0.20000000298023223876953125f * waveB)) * smoothstep(0.23999999463558197021484375f, 0.920000016689300537109375f, uv.y)) * wing;
        float3 auroraTint = lerp(lerp(accentA, accentB, (0.5f + (0.5f * waveA)).xxx), float3(0.449999988079071044921875f, 0.7200000286102294921875f, 0.980000019073486328125f), (lightBlend * 0.5f).xxx);
        sky += (((auroraTint * aurora) * (kingArena ? 0.0949999988079071044921875f : 0.064999997615814208984375f)) * lerp(1.0f, 0.550000011920928955078125f, lightBlend));
        if (uv.y < 0.36000001430511474609375f)
        {
            float dy = max(0.01400000043213367462158203125f, 0.36000001430511474609375f - uv.y);
            float z = 0.2800000011920928955078125f / dy;
            float aspect = size.x / max(1.0f, size.y);
            float2 grid = float2((((uv.x - 0.5f) * aspect) * z) * 1.4500000476837158203125f, (z * 0.75f) + (time * ((0.4799999892711639404296875f + (intensity * 1.14999997615814208984375f)) + (danger * 0.85000002384185791015625f))));
            float2 cell = abs(frac(grid) - 0.5f.xx);
            float aa = clamp(0.017999999225139617919921875f * z, 0.01200000010430812835693359375f, 0.14000000059604644775390625f);
            float lineX = 1.0f - smoothstep(0.0f, aa, 0.5f - cell.x);
            float lineZ = 1.0f - smoothstep(0.0f, aa * 1.2000000476837158203125f, 0.5f - cell.y);
            float gridMask = max(lineX, lineZ);
            float distFade = smoothstep(0.0f, 0.1599999964237213134765625f, dy) * smoothstep(22.0f, 1.39999997615814208984375f, z);
            float3 floorHue = lerp(accentA, accentB, clamp((z * 0.07999999821186065673828125f) + (danger * 0.5f), 0.0f, 1.0f).xxx);
            sky = lerp(sky + (((floorHue * gridMask) * distFade) * (kingArena ? 0.1599999964237213134765625f : 0.10999999940395355224609375f)), lerp(sky, float3(0.540000021457672119140625f, 0.680000007152557373046875f, 0.87999999523162841796875f), ((gridMask * distFade) * 0.2199999988079071044921875f).xxx), lightBlend.xxx);
            sky += (((lerp(accentA, accentB, 0.3499999940395355224609375f.xxx) * exp((-dy) * 15.0f)) * (kingArena ? 0.119999997317790985107421875f : 0.07500000298023223876953125f)) * lerp(1.0f, 0.449999988079071044921875f, lightBlend));
        }
        else
        {
            sky += (((lerp(accentA, accentB, 0.5f.xxx) * exp((-(uv.y - 0.36000001430511474609375f)) * 14.0f)) * (kingArena ? 0.100000001490116119384765625f : 0.054999999701976776123046875f)) * lerp(1.0f, 0.449999988079071044921875f, lightBlend));
        }
        if (danger > 0.0500000007450580596923828125f)
        {
            float dangerPulse = 0.64999997615814208984375f + (0.3499999940395355224609375f * sin(time * (5.0f + (5.0f * danger))));
            sky += (((float3(0.88999998569488525390625f, 0.100000001490116119384765625f, 0.3400000035762786865234375f) * danger) * dangerPulse) * ((0.054999999701976776123046875f * wing) + 0.02500000037252902984619140625f));
        }
    }
    float2 field = pixel / (46.0f * unit).xx;
    float2 id = floor(field);
    int2 cellId = int2(id);
    uint _610_dummy_parameter;
    int2 tableDims = int2(spvTextureSize(starTable, uint(0), _610_dummy_parameter));
    bool _616 = cellId.x >= 0;
    bool _622;
    if (_616)
    {
        _622 = cellId.y >= 0;
    }
    else
    {
        _622 = _616;
    }
    bool _630;
    if (_622)
    {
        _630 = cellId.x < tableDims.x;
    }
    else
    {
        _630 = _622;
    }
    bool _638;
    if (_630)
    {
        _638 = cellId.y < tableDims.y;
    }
    else
    {
        _638 = _630;
    }
    float4 _639;
    if (_638)
    {
        _639 = starTable.Load(int3(cellId, 0));
    }
    else
    {
        float2 param_2 = id;
        _639 = starData(param_2);
    }
    float4 star = _639;
    float2 delta = abs(frac(field) - star.yz) * 46.0f;
    bool sparkle = star.x > 0.953999996185302734375f;
    if ((max(delta.x, delta.y) < 1.5f) || sparkle)
    {
        float2 param_3 = id;
        float2 d = abs(frac(field) - starCenter(param_3)) * 46.0f;
        float radius = max(d.x, d.y);
        float shine = 1.0f - smoothstep(0.4000000059604644775390625f, 1.39999997615814208984375f, radius);
        if (sparkle)
        {
            shine += ((1.0f - smoothstep(0.300000011920928955078125f, 1.10000002384185791015625f, min(d.x, d.y))) * (1.0f - smoothstep(2.0f, 5.0f, radius)));
            shine += (0.2800000011920928955078125f * exp((-0.0500000007450580596923828125f) * dot(d, d)));
        }
        float3 _723;
        if (kingArena)
        {
            _723 = lerp(float3(1.0f, 0.800000011920928955078125f, 0.2800000011920928955078125f), float3(1.0f, 0.319999992847442626953125f, 0.449999988079071044921875f), star.w.xxx);
        }
        else
        {
            _723 = lerp(float3(0.5099999904632568359375f, 0.589999973773956298828125f, 1.0f), float3(1.0f, 0.62999999523162841796875f, 0.9700000286102294921875f), star.w.xxx);
        }
        float3 tint = _723;
        tint = lerp(tint, float3(0.920000016689300537109375f, 0.9700000286102294921875f, 1.0f), (lightBlend * 0.75f).xxx);
        float pulse = 0.300000011920928955078125f + (0.25f * sin((star.x * 100.0f) + (time * 1.5f)));
        float _771;
        if (menu)
        {
            _771 = 1.0f;
        }
        else
        {
            _771 = kingArena ? 0.579999983310699462890625f : 0.4199999868869781494140625f;
        }
        sky += ((((tint * min(1.0f, shine)) * (pulse + (sparkle ? 0.5f : 0.0f))) * _771) * lerp(1.0f, 0.3499999940395355224609375f, lightBlend));
    }
    if (((!menu) && kingArena) && (time > 0.0f))
    {
        float2 emberUv = float2(pixel.x, pixel.y - ((time * 38.0f) * unit)) / (34.0f * unit).xx;
        float2 eid = floor(emberUv);
        float2 param_4 = eid + 41.0f.xx;
        float2 ed = abs(frac(emberUv) - starCenter(param_4)) * 34.0f;
        float2 param_5 = eid + 73.0f.xx;
        float eSeed = hash(param_5);
        bool _836 = eSeed > 0.7799999713897705078125f;
        bool _846;
        if (_836)
        {
            _846 = max(ed.x, ed.y) < 2.400000095367431640625f;
        }
        else
        {
            _846 = _836;
        }
        if (_846)
        {
            float glow = exp((-0.3499999940395355224609375f) * dot(ed, ed));
            sky += (((lerp(accentA, accentB, frac(eSeed * 13.0f).xxx) * glow) * wing) * 0.37999999523162841796875f);
        }
    }
    float block = floor(26.0f * unit);
    bool _884;
    if (menu)
    {
        _884 = pixel.y < (7.0f * block);
    }
    else
    {
        _884 = menu;
    }
    if (_884)
    {
        float2 cell_1 = floor(pixel / block.xx);
        float side = pow(abs((uv.x * 2.0f) - 1.0f), 2.0f);
        float2 param_6 = float2(cell_1.x, 7.0f);
        float skyline = 1.0f + floor((1.0f + (side * 6.0f)) * hash(param_6));
        float inset = min(min(mod(pixel.x, block), mod(pixel.y, block)), min(block - mod(pixel.x, block), block - mod(pixel.y, block)));
        if ((cell_1.y < skyline) && (inset > 1.0f))
        {
            float2 param_7 = cell_1 + 13.0f.xx;
            float3 hue = lerp(u_blue.xyz, u_violet.xyz, hash(param_7).xxx);
            float2 param_8 = cell_1;
            float3 blockAdd = (hue * (0.100000001490116119384765625f + (0.1599999964237213134765625f * hash(param_8)))) * (1.0f - smoothstep(0.0f, 8.0f, cell_1.y));
            sky = lerp(sky + blockAdd, lerp(sky, (hue * 0.7200000286102294921875f) + 0.449999988079071044921875f.xxx, (0.1599999964237213134765625f * (1.0f - smoothstep(0.0f, 8.0f, cell_1.y))).xxx), lightBlend.xxx);
        }
    }
    color = float4(sky, 1.0f);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    v_uv = stage_input.v_uv;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.color = color;
    return stage_output;
}
