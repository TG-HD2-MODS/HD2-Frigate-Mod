// Engine glow: each of the frigate's four nozzles glows from inside, no plume. A shallow dome in each nozzle
// (models/engine_glow.obj, made by tools/make_charon.py; its UVs are 0..1 across the dome) burns white-hot in the middle,
// shading to bright blue at the rim, with the ribs of the engine's vanes and rings across it, a soft blue halo round the
// edge and a slow, gentle shimmer (no flicker or strobing).
#include "hellforge_shader_transparent.hlsli"
#include "warp_timeline.hlsli"

#define GLOW_BRIGHTNESS 10.0
#define VANES 18.0             // radial ribs round the dome
#define BANDS 4.0              // rings across it
static const float3 GLOW_BLUE = float3(0.10, 0.45, 1.0);
static const float3 GLOW_ICE = float3(0.45, 0.80, 1.0);
static const float3 GLOW_WHITE = float3(0.92, 0.97, 1.0);

Out main(In i)
{
    float t = WarpTime();
    float2 p = hf_uv(i) * 2.0 - 1.0;                         // -1..1 across the dome
    float r = saturate(length(p));
    float a = atan2(p.y, p.x);

    // the vanes and rings: darker lines across the glow, fading out towards the white-hot middle
    float vane = 0.5 + 0.5 * cos(a * VANES);
    float band = 0.5 + 0.5 * cos(r * BANDS * 6.2831853);
    float lines = 1.0 - 0.35 * smoothstep(0.25, 0.6, r) * (pow(vane, 6.0) * 0.8 + pow(band, 8.0) * 0.6);

    float core = exp(-r * r * 7.0);                          // white-hot middle
    float3 colour = lerp(GLOW_BLUE, GLOW_ICE, saturate(1.2 - r));
    colour = lerp(colour, GLOW_WHITE, core);
    float rim = smoothstep(1.0, 0.82, r);                    // the edge of the opening
    float halo = smoothstep(1.0, 0.7, r) * (1.0 - rim) * 0.6;
    float shimmer = 0.93 + 0.07 * Noise(float3(p * 3.0, t * 1.5));

    float k = (rim * lines + halo) * shimmer;
    float3 light = GLOW_BRIGHTNESS * k * colour * (0.7 + 0.8 * core);
    float alpha = saturate(k * (0.75 + 0.25 * core)) * hf_opacity();
    return hf_transparent(i, light, alpha);
}
