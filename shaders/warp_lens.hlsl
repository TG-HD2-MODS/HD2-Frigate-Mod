// Warp lens: the part of the jump that hides the ship, on HellForge's "refract" host (it redraws what is behind it).
// While the jump is held (warp_timeline.hlsli), everything behind the sphere is twisted into a whirlpool and smeared with
// a wide blur, so the ship inside is lost in the sky around it; then the space untwists and the ship is simply there.
// In the middle a vortex opens: dark violet space, Illuminate dark matter, with glowing arms turning into it, wide enough
// to cover the whole ship while it teleports in or out. At the teleport it flashes white, and a displacement wave runs out
// from the middle, bending the scene as it passes.
// Around the outline the effect thins to nothing, so the sphere itself has no edge.
#include "hellforge_shader_refract.hlsli"
#include "warp_timeline.hlsli"

#define LENS_SAMPLES 16
#define TWIST 3.5            // radians the middle turns at full strength
#define BLUR 0.7             // the blur's reach, as a share of the bubble's radius on screen
#define FOV_SCALE 1.4        // 2 tan(half the vertical field of view), about 70 degrees: metres to screen

float2 Rotate(float2 p, float a)
{
    float c = cos(a), n = sin(a);
    return float2(c * p.x - n * p.y, n * p.x + c * p.y);
}

Out main(In i)
{
    float2 screen = hf_screen(i);
    float3 here = hf_scene(screen);

    // The unit's scale from the UV sphere: v runs pole to pole (theta = pi v) and u once around (phi = 2 pi u), so a step
    // of (du, dv) on the sphere is R s * sqrt((2 pi sin(theta) du)^2 + (pi dv)^2) metres.
    float2 uv = hf_uv(i);
    float sinTheta = sin(3.14159265 * uv.y);
    float2 dx = ddx(uv), dy = ddy(uv);
    float modelX = BUBBLE_RADIUS * length(float2(6.2831853 * sinTheta * dx.x, 3.14159265 * dx.y));
    float modelY = BUBBLE_RADIUS * length(float2(6.2831853 * sinTheta * dy.x, 3.14159265 * dy.y));
    float s = (length(ddx(i.world)) + length(ddy(i.world))) / max(modelX + modelY, 1e-6);

    // No early return for strength 0: fxc refuses texture sampling after a branch that depends on the pixel. At 0 the
    // result is `here` anyway.
    float strength = WarpObscure(s) * hf_strength();

    // Where this pixel sits in the bubble's disc on screen: for a sphere, the normal across the camera's plane is the
    // point's offset from the centre over the radius.
    float3 n = hf_normal(i);
    float3 toCamera = normalize(hf_camera() - i.world);
    float facing = saturate(dot(n, toCamera));
    float2 p = float2(dot(n, hf_camera_right()), dot(n, hf_camera_up()));

    float radius = BUBBLE_RADIUS * s;                           // metres
    float depth = max(hf_view_depth(i.world) + radius * facing, 1.0);  // roughly the bubble's centre
    float2 size = hf_target_size();
    float2 perMetre = float2(size.y / size.x, 1.0) / (depth * FOV_SCALE); // screen units per metre, x and y
    float2 toScreen = float2(perMetre.x, -perMetre.y) * radius; // disc offset (-1..1) to screen offset

    // Thin out to nothing at the outline so the sphere has no visible edge.
    float k = strength * smoothstep(0.0, 0.6, facing);

    // The whirlpool: turn the point about the centre, more in the middle, slowly rotating over time.
    float t = WarpTime();
    float twist = k * TWIST * (1.0 - length(p)) + k * t * 1.5;
    float2 q = Rotate(p, twist);

    // The displacement wave: a ring of bent space running out from the middle after the teleport.
    float wave = WarpWave(s);
    float pr = length(p);
    float dw = (pr - wave) / 0.08;
    float ripple = (wave > 0.0 && wave < 1.2) ? exp(-dw * dw) * (1.0 - saturate(wave)) * smoothstep(0.0, 0.6, facing) : 0.0;
    q += (pr > 0.001 ? p / pr : float2(0.0, 0.0)) * ripple * 0.12;
    float2 centre = screen + (q - p) * toScreen;

    // The smear: a golden-angle spiral of samples around the twisted point, its reach growing with the strength.
    float3 sum = 0.0;
    float reach = BLUR * k;
    [unroll] for (int j = 0; j < LENS_SAMPLES; j++)
    {
        float r = sqrt((j + 0.5) / LENS_SAMPLES) * reach;
        float a = j * 2.3999632 + t * 3.0;
        float2 offset = float2(cos(a), sin(a)) * r * toScreen;
        sum += hf_scene(hf_bend(i, screen, centre - screen + offset));
    }
    float3 smeared = sum / LENS_SAMPLES;

    // A purple sheen over the warped space, with a ripple of the swirl through it.
    float swirl = Swirl(float3(q * 3.0, t * 0.7));
    float3 tint = lerp(float3(1.0, 1.0, 1.0), float3(0.75, 0.55, 1.0), k * 0.6);
    float3 colour = lerp(here, smeared * tint, k) + WARP_COLOUR * k * swirl * 0.4;

    // The vortex: in the middle of the disc, dark violet space with spiral arms winding inward, nearly opaque at its heart.
    float vr = length(q);
    float va = atan2(q.y, q.x);
    float arms = 0.5 + 0.5 * sin(va * 3.0 + log(max(vr, 0.02)) * 6.0 + t * 5.0 + swirl * 3.0);
    arms = pow(arms, 3.0);
    float3 vortex = float3(0.03, 0.01, 0.07) + (WARP_COLOUR * 2.5 + WARP_HOT * 1.5 * arms) * arms * (0.4 + 0.6 * smoothstep(0.7, 0.0, vr));
    float fill = k * smoothstep(0.95, 0.6, vr) * 0.97;
    vortex += WARP_HOT * WarpFlash(s) * 30.0 * smoothstep(0.9, 0.0, vr);
    colour = lerp(colour, vortex, fill);
    colour += WARP_HOT * ripple * 1.5;
    return hf_refract(i, colour);
}
