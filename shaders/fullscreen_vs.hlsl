cbuffer MonitorParams : register(b0)
{
    float4 uvRect; // x = uMin, y = vMin, z = uScale, w = vScale
};

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

VSOut main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv  = uvRect.xy + t * uvRect.zw;
    return o;
}
