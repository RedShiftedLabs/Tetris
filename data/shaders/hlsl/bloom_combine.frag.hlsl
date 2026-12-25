cbuffer CombineParams : register(b0, space3)
{
    float4 u_params : packoffset(c0);
};

Texture2D<float4> sceneTexture : register(t0, space2);
SamplerState _sceneTexture_sampler : register(s0, space2);
Texture2D<float4> bloomTexture : register(t1, space2);
SamplerState _bloomTexture_sampler : register(s1, space2);
Texture2D<float4> wideBloomTexture : register(t2, space2);
SamplerState _wideBloomTexture_sampler : register(s2, space2);

static float2 TexCoords;
static float4 FragColor;

struct SPIRV_Cross_Input
{
    float2 TexCoords : TEXCOORD0;
};

struct SPIRV_Cross_Output
{
    float4 FragColor : SV_Target0;
};

void frag_main()
{
    float bloomIntensity = u_params.x;
    float impactPunch = u_params.y;
    bool preserveAlpha = u_params.z > 0.5f;
    float2 centered = TexCoords - 0.5f.xx;
    float4 rawScene = sceneTexture.Sample(_sceneTexture_sampler, TexCoords);
    float3 scene = rawScene.xyz;
    if (impactPunch > 0.001000000047497451305389404296875f)
    {
        float2 split = centered * (impactPunch * 0.00650000013411045074462890625f);
        scene.x = lerp(scene.x, sceneTexture.Sample(_sceneTexture_sampler, TexCoords + split).x, 0.7200000286102294921875f);
        scene.z = lerp(scene.z, sceneTexture.Sample(_sceneTexture_sampler, TexCoords - split).z, 0.7200000286102294921875f);
        scene *= (1.0f + (impactPunch * 0.07999999821186065673828125f));
    }
    float3 tightBloom = bloomTexture.Sample(_bloomTexture_sampler, TexCoords).xyz;
    float3 wideBloom = wideBloomTexture.Sample(_wideBloomTexture_sampler, TexCoords).xyz;
    float3 bloom = (tightBloom * 0.64999997615814208984375f) + (wideBloom * 0.550000011920928955078125f);
    float3 color = scene + (bloom * bloomIntensity);
    float3 over = max(0.0f.xxx, color - 0.85000002384185791015625f.xxx);
    color = (color - over) + (over / (1.0f.xxx + (over * 0.449999988079071044921875f)));
    if (!preserveAlpha)
    {
        float dist2 = dot(centered, centered);
        float vignette = 1.0f - (smoothstep(0.180000007152557373046875f, 0.7200000286102294921875f, dist2) * 0.2199999988079071044921875f);
        color *= vignette;
        FragColor = float4(color, 1.0f);
        return;
    }
    float bloomAlpha = clamp((max(bloom.x, max(bloom.y, bloom.z)) * bloomIntensity) * 0.85000002384185791015625f, 0.0f, 1.0f);
    float outAlpha = clamp(rawScene.w + (bloomAlpha * (1.0f - rawScene.w)), 0.0f, 1.0f);
    FragColor = float4(color, outAlpha);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    TexCoords = stage_input.TexCoords;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
