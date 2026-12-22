// Logo du titre. Recompiler : fxc /T vs_4_0 /E vs /Vn logo_vs /Fh logo_vs.h logo.hlsl ; fxc /T ps_4_0 /E ps /Vn logo_ps /Fh logo_ps.h logo.hlsl
cbuffer C : register(b0) { float4 uvr; float t, alpha; float2 pad; };   // uvr : coin haut gauche, taille
Texture2D<float> tx : register(t0); SamplerState sm : register(s0);
struct V { float4 p : SV_Position; float2 u : TEXCOORD; };
V vs(uint i : SV_VertexID) { V o; float2 c = float2(i & 1, i >> 1); o.p = float4(c.x * 2 - 1, 1 - c.y * 2, 0, 1); o.u = uvr.xy + c * uvr.zw; return o; }
float4 ps(V i) : SV_Target {
    float2 g = i.u * float2(92, 27);                       // unites du jeu
    float x = t * 75 - 35, w = (g.x - x) / 9;       // a l'apparition, une seule vague de gauche a droite et son reflet ; ensuite rien ne bouge
    i.u.y += 3.4 * exp(-w * w) / 27;
    float m = tx.SampleBias(sm, i.u, -0.6), isl = step(43, g.x), h = 0;
    [unroll] for (int k = 0; k < 12; k++) { float s, c; sincos(k * 0.5236, s, c); h += tx.SampleLevel(sm, i.u + float2(c / 92, s / 27) * (k % 2 ? 1.0 : 2.1), 3); }
    h /= 12;
    float3 blue = lerp(float3(0.42, 0.74, 1), float3(0.15, 0.47, 1), saturate(g.y / 27));
    float badge = step(13.5, g.y) * (1 - isl);
    float3 col = lerp(float3(0.95, 0.97, 1), blue, max(isl, badge));
    float sh = exp(-pow((g.x + g.y * 0.6 - x - 6) / 6, 2));
    col = lerp(col, 1, sh * 0.85);
    float glow = h * (0.25 + 0.5 * sh) * max(isl, 0.35);
    float a = m + (1 - m) * glow;
    float3 gc = float3(0.1, 0.42, 1);
    return float4((col * m + gc * (1 - m) * glow) * alpha, a * alpha);   // alpha deja multiplie
}
