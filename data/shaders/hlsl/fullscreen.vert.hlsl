static float4 gl_Position;
static float2 aPos;
static float2 v_uv;

struct SPIRV_Cross_Input
{
    float2 aPos : TEXCOORD0;
};

struct SPIRV_Cross_Output
{
    float2 v_uv : TEXCOORD0;
    float4 gl_Position : SV_Position;
};

void vert_main()
{
    gl_Position = float4(aPos, 0.0f, 1.0f);
    v_uv = (aPos * 0.5f) + 0.5f.xx;
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    aPos = stage_input.aPos;
    vert_main();
    SPIRV_Cross_Output stage_output;
    stage_output.gl_Position = gl_Position;
    stage_output.v_uv = v_uv;
    return stage_output;
}
