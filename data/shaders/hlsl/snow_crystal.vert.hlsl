cbuffer SnowParams : register(b0, space1)
{
    row_major float4x4 u_uViewProj : packoffset(c0);
};


static float4 gl_Position;
static float4 aCenterSize;
static float2 aQuadPos;
static float2 v_local;
static float4 v_color;
static float4 aColor;
static float4 v_seed;
static float4 aSeedParams;

struct SPIRV_Cross_Input
{
    float2 aQuadPos : TEXCOORD0;
    float4 aCenterSize : TEXCOORD1;
    float4 aColor : TEXCOORD2;
    float4 aSeedParams : TEXCOORD3;
};

struct SPIRV_Cross_Output
{
    float2 v_local : TEXCOORD0;
    float4 v_color : TEXCOORD1;
    float4 v_seed : TEXCOORD2;
    float4 gl_Position : SV_Position;
};

void vert_main()
{
    float c = cos(aCenterSize.w);
    float s = sin(aCenterSize.w);
    float2 scaled = aQuadPos * (aCenterSize.z * 2.400000095367431640625f);
    float2 rotated = float2((scaled.x * c) - (scaled.y * s), (scaled.x * s) + (scaled.y * c));
    gl_Position = mul(float4(aCenterSize.xy + rotated, 0.0f, 1.0f), u_uViewProj);
    v_local = aQuadPos * 2.400000095367431640625f;
    v_color = aColor;
    v_seed = aSeedParams;
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    aCenterSize = stage_input.aCenterSize;
    aQuadPos = stage_input.aQuadPos;
    aColor = stage_input.aColor;
    aSeedParams = stage_input.aSeedParams;
    vert_main();
    SPIRV_Cross_Output stage_output;
    stage_output.gl_Position = gl_Position;
    stage_output.v_local = v_local;
    stage_output.v_color = v_color;
    stage_output.v_seed = v_seed;
    return stage_output;
}
