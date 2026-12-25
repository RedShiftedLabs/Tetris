Texture2DArray<float4> uBlockArray : register(t0, space2);
SamplerState _uBlockArray_sampler : register(s0, space2);

static float4 FragColor;
static float2 v_uv;
static float v_layer;
static float4 v_color;

struct SPIRV_Cross_Input
{
    float2 v_uv : TEXCOORD0;
    float4 v_color : TEXCOORD1;
    float v_layer : TEXCOORD2;
};

struct SPIRV_Cross_Output
{
    float4 FragColor : SV_Target0;
};

void frag_main()
{
    FragColor = uBlockArray.Sample(_uBlockArray_sampler, float3(v_uv, v_layer)) * v_color;
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    v_uv = stage_input.v_uv;
    v_layer = stage_input.v_layer;
    v_color = stage_input.v_color;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
