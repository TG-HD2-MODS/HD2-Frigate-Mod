// The jump's timeline, shared by the bubble and the lens. The mod drives both units' scale s the same way, and each shader
// reads s back and turns it into these phases (see BubbleScale in src/warp_bubble_test.c for the times):
//   s 0    -> 0.8   the bubble bursts open and the middle closes over
//   s 0.8  -> 1.1   held: the dark-matter vortex hides what is inside it. At s = WARP_JUMP the ship teleports in (or
//                   out) under a single flash, and a displacement wave runs out from it.
//   s 1.1  -> 1.5   the middle clears: the ship is simply there (or gone)
//   s 1.1  -> 1.75  the bubble's rim swells and fades out
// The ring and the light column follow the same scale.
#ifndef WARP_TIMELINE_HLSLI
#define WARP_TIMELINE_HLSLI

static const float BUBBLE_RADIUS = 45.5;                 // models/sphere.obj's radius in metres (was 65, 0.9.2 shrank it)
static const float3 WARP_COLOUR = float3(0.55, 0.22, 1.0); // purple
static const float3 WARP_HOT = float3(0.85, 0.75, 1.0);    // a hot, near-white purple
static const float3 WARP_CYAN = float3(0.35, 0.65, 1.0);   // the lattice's cold blue-violet

float WarpOpen(float s) { return saturate(s / 0.8); }
float WarpObscure(float s) { return smoothstep(0.3, 0.8, s) * (1.0 - smoothstep(1.1, 1.5, s)); }
float WarpFade(float s) { return 1.0 - saturate((s - 1.1) / 0.65); }

// The moment of the teleport: the code spawns (or removes) the ship when the scale passes this (SHIP_AT in the C file).
static const float WARP_JUMP = 1.025;
// The flash: one short pulse at the teleport, about a tenth of a second. One flash a jump, well under three a second.
float WarpFlash(float s) { float d = (s - WARP_JUMP) / 0.012; return exp(-d * d); }
// The displacement wave's radius as a share of the bubble's, from the teleport out to the edge.
float WarpWave(float s) { return (s - WARP_JUMP) / 0.15; }

// hf_time, wrapped so noise keeps its precision in long sessions.
float WarpTime() { return frac(hf_time() / 600.0) * 600.0; }

float Hash(float3 p)
{
    p = frac(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return frac((p.x + p.y) * p.z);
}

float Noise(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = Hash(i), n100 = Hash(i + float3(1, 0, 0)), n010 = Hash(i + float3(0, 1, 0)), n110 = Hash(i + float3(1, 1, 0));
    float n001 = Hash(i + float3(0, 0, 1)), n101 = Hash(i + float3(1, 0, 1)), n011 = Hash(i + float3(0, 1, 1)), n111 = Hash(i + float3(1, 1, 1));
    float x00 = lerp(n000, n100, f.x), x10 = lerp(n010, n110, f.x), x01 = lerp(n001, n101, f.x), x11 = lerp(n011, n111, f.x);
    return lerp(lerp(x00, x10, f.y), lerp(x01, x11, f.y), f.z);
}

float Swirl(float3 p)
{
    float sum = 0.0, amp = 0.5;
    [unroll] for (int k = 0; k < 4; k++)
    {
        sum += amp * Noise(p);
        p = p * 2.03 + 1.7;
        amp *= 0.5;
    }
    return sum;
}

// A hex lattice in 2D: x is how close p is to a cell's edge (1 on the edge, 0 at the middle), yz the cell's id.
float3 HexLattice(float2 p)
{
    const float2 r = float2(1.0, 1.7320508);
    const float2 h = r * 0.5;
    float2 a = p - r * floor(p / r) - h;
    float2 b = (p - h) - r * floor((p - h) / r) - h;
    float2 g = dot(a, a) < dot(b, b) ? a : b;
    float d = max(dot(abs(g), float2(0.5, 0.8660254)), abs(g.x)); // 0 at the middle, 0.5 at the edge
    return float3(d * 2.0, p - g);
}

// Crackling arcs, as across the warp pack's field: thin bright threads where a moving noise crosses its middle value.
float Arcs(float3 p, float t)
{
    float n1 = Noise(p * 2.2 + float3(t * 2.7, -t * 1.9, t * 2.3));
    float n2 = Noise(p * 4.7 + float3(-t * 3.1, t * 2.2, t * 1.3));
    float a = 1.0 - abs(n1 * 2.0 - 1.0);
    float b = 1.0 - abs(n2 * 2.0 - 1.0);
    return pow(saturate(a), 28.0) + 0.5 * pow(saturate(b), 36.0); // saturate: fxc cannot see these are never negative
}

#endif
