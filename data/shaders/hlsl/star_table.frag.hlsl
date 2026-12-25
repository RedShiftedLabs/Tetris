static float4 gl_FragCoord;
static float4 data;
static float2 v_uv;

struct SPIRV_Cross_Input
{
    float2 v_uv : TEXCOORD0;
    float4 gl_FragCoord : SV_Position;
};

struct SPIRV_Cross_Output
{
    float4 data : SV_Target0;
};

float hash(float2 p)
{
    float3 q = frac(p.xyx * float3(0.103100001811981201171875f, 0.10300000011920928955078125f, 0.097300000488758087158203125f));
    q += dot(q, q.yzx + 33.3300018310546875f.xxx).xxx;
    return frac((q.x + q.y) * q.z);
}

float2 starCenter(float2 id)
{
    float2 param = id + 7.0f.xx;
    float2 param_1 = id + 19.0f.xx;
    return 0.1500000059604644775390625f.xx + (float2(hash(param), hash(param_1)) * 0.699999988079071044921875f);
}

void frag_main()
{
    float2 id = floor(gl_FragCoord.xy);
    float2 param = id;
    float2 param_1 = id;
    float2 param_2 = id + 4.0f.xx;
    data = float4(hash(param), starCenter(param_1), hash(param_2));
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    gl_FragCoord = stage_input.gl_FragCoord;
    gl_FragCoord.w = 1.0 / gl_FragCoord.w;
    v_uv = stage_input.v_uv;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.data = data;
    return stage_output;
}
