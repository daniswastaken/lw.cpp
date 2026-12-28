Texture2D<float4> texRGB : register(t0);
SamplerState       samp   : register(s0);

struct PSIn
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(PSIn i) : SV_TARGET
{
    float3 rgb = texRGB.Sample(samp, i.uv).rgb;
    return float4(rgb, 1.0);
}
