Texture2D<float4> sourceTexture : register(t0, space2);
SamplerState _sourceTexture_sampler : register(s0, space2);

static float4 FragColor;
static float2 TexCoords;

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
    FragColor = sourceTexture.Sample(_sourceTexture_sampler, TexCoords);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    TexCoords = stage_input.TexCoords;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
