Texture2D<float4> uTextAtlas : register(t0, space2);
SamplerState _uTextAtlas_sampler : register(s0, space2);

static float2 v_uv;
static float4 FragColor;
static float4 v_color;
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
    float2 dx = ddx(v_uv) * 0.25f;
    float2 dy = ddy(v_uv) * 0.25f;
    float coverage = ((uTextAtlas.SampleBias(_uTextAtlas_sampler, (v_uv - dx) - dy, -1.0f).x + uTextAtlas.SampleBias(_uTextAtlas_sampler, (v_uv + dx) - dy, -1.0f).x) + uTextAtlas.SampleBias(_uTextAtlas_sampler, (v_uv - dx) + dy, -1.0f).x) + uTextAtlas.SampleBias(_uTextAtlas_sampler, (v_uv + dx) + dy, -1.0f).x;
    FragColor = float4(v_color.xyz, (v_color.w * coverage) * 0.25f);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    v_uv = stage_input.v_uv;
    v_color = stage_input.v_color;
    v_layer = stage_input.v_layer;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.FragColor = FragColor;
    return stage_output;
}
