Texture2D<float>  texY  : register(t0);
Texture2D<float2> texUV : register(t1);
SamplerState      samp  : register(s0);

struct PSIn
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(PSIn i) : SV_TARGET
{
    // BT.709 limited range (Y: 16..235, Cb/Cr: 16..240)
    float y  = (texY.Sample(samp, i.uv) - (16.0 / 255.0)) * (255.0 / 219.0);
    float2 c = (texUV.Sample(samp, i.uv) - 0.5) * (255.0 / 224.0);

    float r = y + 1.5748 * c.y;
    float g = y - 0.1873 * c.x - 0.4681 * c.y;
    float b = y + 1.8556 * c.x;

    return float4(saturate(float3(r, g, b)), 1.0);
}
