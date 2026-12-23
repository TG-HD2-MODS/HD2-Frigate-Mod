// Warp column: a tall column of light above the bubble (models/beam.obj, 17.5 m radius, 800 m high) on the "transparent"
// host, that the ship comes down through, with streaks pouring down it. It is lit while the jump is held and dies away
// as the middle clears (warp_timeline.hlsli).
#include "hellforge_shader_transparent.hlsli"
#include "warp_timeline.hlsli"

#define BEAM_HEIGHT 800.0
#define BEAM_BRIGHTNESS 6.0

Out main(In i)
{
    float s = (length(ddx(i.world)) + length(ddy(i.world))) / max(length(ddx(i.obj.xyz)) + length(ddy(i.obj.xyz)), 1e-6);
    float t = WarpTime();
    float on = smoothstep(0.1, 0.6, s) * (1.0 - smoothstep(1.1, 1.4, s));

    float h = saturate(i.obj.z / BEAM_HEIGHT);               // 0 at the bubble, 1 at the top
    float turn = atan2(i.obj.y, i.obj.x) * 0.1591549 + 0.5;
    float streak = 1.0 - abs(Noise(float3(turn * 18.0, h * 30.0 + t * 25.0, 0.0)) * 2.0 - 1.0);
    streak = pow(streak, 6.0);

    float core = pow(hf_facing(i), 2.0);                     // brightest down the middle of the column
    float fadeTop = 1.0 - smoothstep(0.5, 1.0, h);
    float k = on * fadeTop;

    float3 colour = BEAM_BRIGHTNESS * k * (WARP_COLOUR * (0.6 + 1.5 * streak) + WARP_HOT * core * 1.2);
    float alpha = saturate(k * (0.25 + 0.5 * core + 0.6 * streak)) * hf_soft(i, 2.0) * hf_opacity();
    return hf_transparent(i, colour, alpha);
}
