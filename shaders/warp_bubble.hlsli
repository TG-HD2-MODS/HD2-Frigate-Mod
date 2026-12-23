// Warp bubble: the glowing part of the jump, on HellForge's "transparent" host (it adds light to the scene).
// A translucent purple sphere with a bright rim and swirling bands, crackling arcs running over it (after the warp pack's
// field) and a hex lattice that lights up in a sweep from top to bottom (after Illuminate warp tech). With WARP_CORE 1
// its middle also flares to a hot glow while the ship arrives. Each warp_bubble_*.hlsl sets the defines and includes this.
#include "hellforge_shader_transparent.hlsli"
#include "warp_timeline.hlsli"

#ifndef WARP_BRIGHTNESS
#define WARP_BRIGHTNESS 8.0
#endif
#ifndef WARP_CORE
#define WARP_CORE 1
#endif
#define CORE_BRIGHTNESS 20.0
#define ARC_BRIGHTNESS 40.0
#define LATTICE_BRIGHTNESS 14.0
#define FLASH_BRIGHTNESS 35.0

Out main(In i)
{
    // The unit's scale: how much bigger the world is than the model.
    float worldStep = length(ddx(i.world)) + length(ddy(i.world));
    float modelStep = length(ddx(i.obj.xyz)) + length(ddy(i.obj.xyz));
    float s = worldStep / max(modelStep, 1e-6);

    float open = WarpOpen(s);
    float life = open * open * WarpFade(s);

    float3 dir = normalize(i.obj.xyz);
    float t = WarpTime();
    float swirl = Swirl(dir * 3.0 + float3(0.0, 0.0, t * 0.9));
    float bands = 0.5 + 0.5 * sin(dot(dir, float3(0.3, 0.8, 0.5)) * 18.0 - t * 6.0 + swirl * 6.0);

    float facing = hf_facing(i);
    float rim = pow(1.0 - facing, 3.0);          // bright at the outline
    float body = 0.15 + 0.85 * swirl * bands;    // faint swirling fill

    float3 colour = WARP_BRIGHTNESS * life * (WARP_COLOUR * (rim * 2.5 + body * 0.6) + WARP_HOT * rim * 0.6);
    float alpha = life * (rim * 0.9 + body * 0.35);

    // Arcs, strongest while the jump is held.
    float arcs = Arcs(dir * 2.5, t) * (0.3 + 0.7 * WarpObscure(s)) * open * WarpFade(s);
    colour += ARC_BRIGHTNESS * arcs * WARP_HOT;
    alpha += arcs;

    // The lattice: cells round the sphere, lit by a sweep from the top down while it opens, each flickering out on its own.
    float around = atan2(dir.y, dir.x) * 0.1591549 + 0.5;   // 0..1 round the up axis
    float3 hex = HexLattice(float2(around * 24.0, dir.z * 7.0));
    float front = lerp(1.2, -1.2, saturate((s - 0.1) / 1.0));  // the sweep's height
    float cell = Hash(float3(hex.yz, 7.0));
    float lit = smoothstep(0.25, 0.0, abs(dir.z - front)) + smoothstep(0.0, 0.3, dir.z - front) * 0.35 * step(cell, 0.5);
    float edge = smoothstep(0.75, 0.95, hex.x);
    float lattice = edge * lit * WarpFade(s) * open;
    colour += LATTICE_BRIGHTNESS * lattice * WARP_CYAN;
    alpha += lattice * 0.8;

#if WARP_CORE
    // The middle: a hot glow, brightest straight through the centre, rippling with the swirl.
    float core = WarpObscure(s) * pow(facing, 1.5) * (0.75 + 0.25 * swirl);
    colour += CORE_BRIGHTNESS * core * lerp(WARP_COLOUR, WARP_HOT, 0.6);
    alpha += core;
#endif

    // The teleport's flash: the whole bubble kicks bright for a moment, hottest in the middle.
    float flash = WarpFlash(s) * (0.4 + 0.6 * pow(facing, 2.0));
    colour += FLASH_BRIGHTNESS * flash * WARP_HOT;
    alpha += flash;

    return hf_transparent(i, colour, saturate(alpha) * hf_soft(i, 3.0) * hf_opacity());
}
