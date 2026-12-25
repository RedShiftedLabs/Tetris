cbuffer UiShapeParams : register(b0, space1)
{
    row_major float4x4 u_uProjection : packoffset(c0);
};


static float4 gl_Position;
static float4 aRect;
static float2 aPos;
static float2 v_localPos;
static float2 v_uv;
static float v_topFrac;
static float4 v_color;
static float4 aColor;
static float4 v_borderColor;
static float4 aBorderColor;
static float2 v_size;
static float4 v_params;
static float4 aParams;

struct SPIRV_Cross_Input
{
    float2 aPos : TEXCOORD0;
    float4 aRect : TEXCOORD1;
    float4 aColor : TEXCOORD2;
    float4 aBorderColor : TEXCOORD3;
    float4 aParams : TEXCOORD4;
};

struct SPIRV_Cross_Output
{
    float2 v_localPos : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
    float v_topFrac : TEXCOORD2;
    float4 v_color : TEXCOORD3;
    float4 v_borderColor : TEXCOORD4;
    float2 v_size : TEXCOORD5;
    float4 v_params : TEXCOORD6;
    float4 gl_Position : SV_Position;
};

void vert_main()
{
    float2 worldPos = aRect.xy + (aPos * aRect.zw);
    gl_Position = mul(float4(worldPos, 0.0f, 1.0f), u_uProjection);
    v_localPos = aPos;
    v_uv = aPos + 0.5f.xx;
    float _63;
    if (u_uProjection[1].y < 0.0f)
    {
        _63 = 0.5f - aPos.y;
    }
    else
    {
        _63 = aPos.y + 0.5f;
    }
    v_topFrac = _63;
    v_color = aColor;
    v_borderColor = aBorderColor;
    v_size = aRect.zw;
    v_params = aParams;
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    aRect = stage_input.aRect;
    aPos = stage_input.aPos;
    aColor = stage_input.aColor;
    aBorderColor = stage_input.aBorderColor;
    aParams = stage_input.aParams;
    vert_main();
    SPIRV_Cross_Output stage_output;
    stage_output.gl_Position = gl_Position;
    stage_output.v_localPos = v_localPos;
    stage_output.v_uv = v_uv;
    stage_output.v_topFrac = v_topFrac;
    stage_output.v_color = v_color;
    stage_output.v_borderColor = v_borderColor;
    stage_output.v_size = v_size;
    stage_output.v_params = v_params;
    return stage_output;
}
