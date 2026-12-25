cbuffer ExtractParams : register(b0, space3)
{
    float4 u_params : packoffset(c0);
};

Texture2D<float4> sceneTexture : register(t0, space2);
SamplerState _sceneTexture_sampler : register(s0, space2);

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
    float4 color = sceneTexture.Sample(_sceneTexture_sampler, TexCoords);
    float threshold = u_params.x;
    float lum = dot(color.xyz, float3(0.2125999927520751953125f, 0.715200006961822509765625f, 0.072200000286102294921875f));
    float peak = max(color.x, max(color.y, color.z));
    float chroma = peak - min(color.x, min(color.y, color.z));
    float energy = max(lum * 0.7599999904632568359375f, peak * (0.64999997615814208984375f + (0.300000011920928955078125f * chroma)));
    float knee = 0.100000001490116119384765625f;
    float weight = smoothstep(threshold - knee, threshold + knee, energy);
    FragColor = float4(color.xyz * weight, 1.0f);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    TexCoords = stage_input.TexCoords;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
