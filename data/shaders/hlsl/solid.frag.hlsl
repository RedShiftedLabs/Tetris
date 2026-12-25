static float4 FragColor;
static float4 v_color;
static float2 v_uv;
static float v_layer;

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
    FragColor = v_color;
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    v_color = stage_input.v_color;
    v_uv = stage_input.v_uv;
    v_layer = stage_input.v_layer;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
