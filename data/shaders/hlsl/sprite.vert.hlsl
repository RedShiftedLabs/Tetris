cbuffer SpriteParams : register(b0, space1)
{
    row_major float4x4 u_uViewProj : packoffset(c0);
    float4 u_uTint : packoffset(c4);
};


static float4 gl_Position;
static float2 aPos;
static float2 v_uv;
static float2 aUv;
static float4 v_color;
static float4 aColor;
static float v_layer;
static float aLayer;

struct SPIRV_Cross_Input
{
    float2 aPos : TEXCOORD0;
    float2 aUv : TEXCOORD1;
    float4 aColor : TEXCOORD2;
    float aLayer : TEXCOORD3;
};

struct SPIRV_Cross_Output
{
    float2 v_uv : TEXCOORD0;
    float4 v_color : TEXCOORD1;
    float v_layer : TEXCOORD2;
    float4 gl_Position : SV_Position;
};

void vert_main()
{
    gl_Position = mul(float4(aPos, 0.0f, 1.0f), u_uViewProj);
    v_uv = aUv;
    v_color = aColor * u_uTint;
    v_layer = aLayer;
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    aPos = stage_input.aPos;
    aUv = stage_input.aUv;
    aColor = stage_input.aColor;
    aLayer = stage_input.aLayer;
    vert_main();
    SPIRV_Cross_Output stage_output;
    stage_output.gl_Position = gl_Position;
    stage_output.v_uv = v_uv;
    stage_output.v_color = v_color;
    stage_output.v_layer = v_layer;
    return stage_output;
}
