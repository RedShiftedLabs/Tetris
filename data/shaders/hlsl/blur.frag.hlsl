cbuffer BlurParams : register(b0, space3)
{
    float4 u_texelDir : packoffset(c0);
};

Texture2D<float4> image : register(t0, space2);
SamplerState _image_sampler : register(s0, space2);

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
    float2 step1 = u_texelDir.xy * 1.384615421295166015625f;
    float2 step2 = u_texelDir.xy * 3.23076915740966796875f;
    float3 result = ((image.Sample(_image_sampler, TexCoords).xyz * 0.227026998996734619140625f) + ((image.Sample(_image_sampler, TexCoords + step1).xyz + image.Sample(_image_sampler, TexCoords - step1).xyz) * 0.3162162005901336669921875f)) + ((image.Sample(_image_sampler, TexCoords + step2).xyz + image.Sample(_image_sampler, TexCoords - step2).xyz) * 0.0702702999114990234375f);
    FragColor = float4(result, 1.0f);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    TexCoords = stage_input.TexCoords;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
