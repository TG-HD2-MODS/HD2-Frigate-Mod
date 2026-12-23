// Warp ring: a flat disc at the bubble's equator (models/ring.obj, 66.5 m radius) on the "transparent" host, after the
// rings Illuminate warp tech throws out: a bright outer ring, two dashed rings turning opposite ways inside it and a faint
// hex lattice, opening and fading with the jump (warp_timeline.hlsli).
#include "hellforge_shader_transparent.hlsli"
#include "warp_timeline.hlsli"

#define RING_RADIUS 66.5
#define RING_BRIGHTNESS 10.0

float Band(float x, float at, float width) { float d = (x - at) / width; return exp(-d * d); }

Out main(In i)
{
    float s = (length(ddx(i.world)) + length(ddy(i.world))) / max(length(ddx(i.obj.xyz)) + length(ddy(i.obj.xyz)), 1e-6);
    float t = WarpTime();
    float open = WarpOpen(s);
    float life = open * WarpFade(s);

    float rn = length(i.obj.xy) / RING_RADIUS;            // 0 middle, 1 edge
    float turn = atan2(i.obj.y, i.obj.x) * 0.1591549 + 0.5; // 0..1 round

    float outer = Band(rn, 0.95, 0.015) * 1.5 + Band(rn, 0.95, 0.06) * 0.3;
    float dashA = step(0.4, frac(turn * 12.0 + t * 0.25)) * Band(rn, 0.8, 0.012);
    float dashB = step(0.55, frac(turn * 36.0 - t * 0.4)) * Band(rn, 0.66, 0.01);
    float ticks = step(0.85, frac(turn * 72.0)) * Band(rn, 0.88, 0.02) * 0.6;
    float3 hex = HexLattice(i.obj.xy / 5.0);
    float grid = smoothstep(0.8, 0.95, hex.x) * smoothstep(0.95, 0.4, rn) * 0.25 * WarpObscure(s);

    float glow = outer + dashA + dashB + ticks;
    float3 colour = RING_BRIGHTNESS * life * (glow * lerp(WARP_COLOUR, WARP_HOT, 0.35) + grid * WARP_CYAN);
    float alpha = saturate(life * (glow + grid)) * hf_opacity();
    return hf_transparent(i, colour, alpha);
}
