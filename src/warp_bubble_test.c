/* Warp Bubble Test: a throwaway HellForge test mod for Sublight Frigate Support's jump effect.
 *
 * The lore: Super Earth has repurposed captured Illuminate dark-matter tech, as it did for the warp pack, so this one
 * specialised frigate can teleport straight into an operation zone. The jump is our own shaders, all driven by one
 * number, the units' scale (shaders/warp_timeline.hlsli):
 *   - the bubble (warp_bubble.hlsli): a purple sphere with crackling arcs, after the warp pack's field, a hex lattice
 *     lit by a sweep, after Illuminate warp tech, and a hot core
 *   - the lens (warp_lens.hlsl): twists and smears what is behind it, with a dark-matter vortex opening in the middle,
 *     a flash at the teleport and a displacement wave running out from it
 *   - the ring (warp_ring.hlsl): Illuminate-style dashed rings thrown out at the bubble's equator
 *   - the column (warp_beam.hlsl): a column of light above the bubble
 * The ship teleports at the flash in the middle of the hold, while the vortex covers it. Leaving, it first wobbles like
 * jelly as it shrinks to nothing, then vanishes at the flash; arriving, it is there whole at the flash and wobbles as it
 * settles (ShipWobble). Ship model: Project Charon: Heavy Frigate by Kado3D, modified (tools/make_charon.py). The
 * Pelican stands in if it is not loaded.
 * Its engines glow blue (warp_engine_glow.hlsl, a unit of its own kept on the ship). While it holds, its two Rocket
 * Sentry style turrets fire at the flying enemies in FLYERS within AA_RANGE, never through the ship: see RunTurrets.
 *
 * Call the "Warp Bubble Test" stratagem (an Orbital Smoke Strike underneath) or Resupply in a SOLO mission and look up:
 * everything happens HEIGHT metres above the beacon, one variant every SLOT_SECONDS: jump in, hold, jump out. The log
 * names each as it runs: <installation>\logs\sessions\<session>\game\mod-sfs.warp-bubble-test.log */
#include "hellforge_mod.h"
#include "hellforge_globals.h"
#include "turret_arcs.h" /* the turrets' joints, racks and arcs: tools/make_charon.py writes it */

#include <math.h>
#include <string.h>

#define UNIT_TYPE 0xE0A48D0BE9A7453Full   /* the engine's resource type of a unit */
#define FRIGATE "sfs/warp_bubble_test/frigate" /* the Charon frigate (tools/make_charon.py, hellforge-data.json) */
#define PELICAN_UNIT 0xEF3A4136B21592CBull /* the stand-in, if the frigate is not loaded */
#define PELICAN_SCALE 3.0f
/* The frigate's material is a copy of the AR-23 Liberator's and uses some of its textures, and the frigate's data rides on
 * the Liberator's bundles, so the mod loads the Liberator's package (packages/generated/loadout/assault_rifle). */
#define PACKAGE_LIBERATOR 0xDBD9381F9EA9788Full
#define HEIGHT 70.0f         /* metres above the beacon: just above the dropships (40-60 m up), so the turrets reach them */
#define SLOT_SECONDS 52.0f   /* one variant: jump in, hold, jump out, pause */
#define JUMP_OUT_AT 45.0f    /* seconds into the slot: time to look at the ship and let its turrets work */
#define BOB_METRES 0.6f      /* the ship rises and falls this much while it holds */
#define BOB_SECONDS 7.0f

/* The effects' scale over a jump, which the shaders turn into their look (shaders/warp_timeline.hlsli):
 *   0 -> 1      OPEN_SECONDS   it bursts open and the middle closes over
 *   1 -> 1.1    HOLD_SECONDS   the vortex hides what is inside: the ship teleports in (or out) at SHIP_AT, under the flash
 *   1.1 -> 1.75 FADE_SECONDS   the middle clears (by 1.5) and the rest fades out
 * The bubble (models/sphere.obj) is 45.5 m in radius, so at 1 it is 91 m across: just more than the frigate's length. */
#define OPEN_SECONDS 0.35f
#define HOLD_SECONDS 0.6f
#define FADE_SECONDS 1.0f
#define HOLD_SCALE 1.1f
#define END_SCALE 1.75f
#define SHIP_AT 0.5f         /* the teleport, this far into a jump: the scale is then 1.025, WARP_JUMP in the shaders,
                                where the flash is. Change both together. */
#define SHRINK_SECONDS 0.3f  /* leaving, the ship's wobbly shrink, ending at the teleport */
#define SETTLE_SECONDS 0.45f /* arriving, the wobble as it settles, from the teleport */
#define WOBBLE_HZ 7.0f       /* how fast it wobbles */

#define MAX_EFFECTS 4

/* The anti-air turrets. The game's MotionManager holds every moving entity's position; the mod keeps the entity ids of
 * the flying enemies in FLYERS as they spawn (HF_ON_SPAWN) and the enemy dropships in the squad transports, forgets
 * them as they die (HF_ON_KILL), looks up where they are, and each turret fires the Rocket Sentry's rocket, unguided,
 * at where the nearest one it can see past the hull (TURRET_ARC) will be when the rocket arrives. */
#define AA_RANGE 450.0f        /* metres from the ship */
#define AA_INTERVAL 0.35f      /* seconds between rockets, the four pods in turn */
#define AA_LOOKUP 0.1f         /* seconds between position lookups (the guided rockets steer by them) */
#define MAX_FLYERS 64
static const uint64_t FLYERS[] = {
    0xDB90077E76FAA025ull, /* Automaton Dropship (the flying one; 0xD84FFC32A6E640A8 is the landed one, a structure) */
    0x282EB766C1FFA6A1ull, /* Automaton Gunship */
    0x64090088502435DDull, /* Shrieker */
    0xF0B26FA9258128D3ull, /* Shrieker (Gloom) */
    0x960B48A421A3FAAAull, /* Dragonroach */
    0xF22D027B37BEF107ull, /* Leviathan */
    0x74E2285C01DA4F71ull, /* Illuminate Dropship (warp ship) */
    0x19E18B46EC55D94Aull, /* Stingray */
};
static const char* const FLYER_NAMES[] = {"Automaton Dropship", "Gunship", "Shrieker", "Shrieker (Gloom)", "Dragonroach",
    "Leviathan", "Illuminate Dropship", "Stingray"};
/* The weapons' joints (tools/make_charon.py prints them): each turret and cannon turns on a yaw joint and tilts on a
 * pitch joint under it. Positions in metres from the frigate's origin; at rest they all face forward (+y). */
typedef struct Mount
{
    const char* yaw;
    const char* pitch;
    float pitchAt[3];          /* the pitch joint */
    int yawNode, pitchNode;    /* their nodes in the frigate's unit, -1 when not found */
    float yawNow, pitchNow;    /* radians: + yaw turns to port (left), + pitch tilts up */
} Mount;
static Mount g_turrets[2] = { /* their pitch joints are TURRET_AT, set at the test's start */
    {"turret_l_yaw", "turret_l_pitch", {0, 0, 0}, -1, -1, 0, 0},
    {"turret_r_yaw", "turret_r_pitch", {0, 0, 0}, -1, -1, 0, 0}};
static Mount g_cannons[2] = {
    {"cannon_l_yaw", "cannon_l_pitch", {-3.74f, 15.00f, -3.15f}, -1, -1, 0, 0},
    {"cannon_r_yaw", "cannon_r_pitch", {3.74f, 15.00f, -3.15f}, -1, -1, 0, 0}};
#define TURRET_YAW_SPEED 1.6f     /* radians a second */
#define TURRET_PITCH_SPEED 1.1f
#define TURRET_PITCH_MIN -0.95f   /* about -54 degrees, as far as they tilt; the hull limits them more (TURRET_ARC) */
#define TURRET_PITCH_MAX 1.45f    /* about 83 degrees */
#define AIM_TOLERANCE 0.09f       /* radians off before they fire (about 5 degrees) */
#define CANNON_TEST 1             /* 1: the cannons sweep slowly while the frigate holds, to show they turn and tilt */

#define GLOW "sfs/warp_bubble_test/engine_glow"

typedef struct Variant
{
    const char* label;
    int wobble;                       /* 1: the ship wobbles as it settles in and as it shrinks away; 0: it is rigid */
    const char* effects[MAX_EFFECTS]; /* the effects' units, from hellforge-data.json; NULL ends the list */
    uint64_t hashes[MAX_EFFECTS];
} Variant;

#define BUBBLE "sfs/warp_bubble_test/bubble_core"
#define LENS "sfs/warp_bubble_test/lens"
#define RING "sfs/warp_bubble_test/ring"
#define BEAM "sfs/warp_bubble_test/beam"

static Variant g_variants[] = {
    {"the frigate teleports in with the wobble, holds 15 s, and shrinks away wobbling", 1, {BUBBLE, LENS, RING, NULL}, {0}},
};
#define VARIANTS (sizeof g_variants / sizeof g_variants[0])

static const HfApi* g_hf;
static uint32_t g_stratagem;
static float g_now;
static int g_running;
static uint32_t g_slot;
static float g_slotStart;
static float g_hold[3];

static uint32_t g_ship;                  /* the ship's handle, 0 for none */
static uint32_t g_glow;                  /* its engine glow's handle, 0 for none */
static int g_isFrigate;                  /* the ship is the frigate (it has turrets and a glow), not the stand-in */

typedef struct Flyer
{
    uint32_t entity;
    uint64_t resource;          /* 0: a squad transport whose spawn was not seen */
    int found, fromSquads, moved;
    float at[3], vel[3];        /* where it is, and its velocity (metres a second) from the last two lookups */
    float seenAt;
} Flyer;
/* Every entity's resource as it spawned (by its index, the low bits), to tell what a squad transport is. */
#define SEEN_SLOTS 8192
static struct { uint32_t entity; uint64_t resource; } g_seen[SEEN_SLOTS];
/* Flyers shot down: a dropship stays in the squad transports while it falls, and is not to be shot again. */
#define DEAD_SLOTS 64
static uint32_t g_dead[DEAD_SLOTS];
static uint32_t g_deadNext;
static float g_rocketSpeed = 120.0f, g_rocketDrop; /* the rocket's speed (m/s) and its gravity (m/s2), from its row */
/* The turrets' rockets, guided by the mod itself: each steers only for the flyer its turret fired at (a HellForge homing
 * rule would take any enemy near its path). A shot asked for is matched to its slot in the projectile pool when it
 * appears there (its type, near its rack, soon after), then turned towards its target every update. */
#define GUIDE_TURN 8.0f       /* radians a second it turns (a 12.5 m circle at 100 m/s), to get under the hull */
#define GUIDE_ARM 12.0f       /* metres it flies straight first, clear of the hull, before it steers */
#define GUIDE_LOOK 0.2f       /* seconds ahead its heading must be clear of the hull */
#define GUIDE_SECONDS 8.0f    /* how long one is steered */
#define MAX_GUIDED 64
typedef struct Guided { int slot; uint32_t target; float since, muzzle[3], side; } Guided; /* slot -1: asked, not seen yet */
static Guided g_guided[MAX_GUIDED];
static uint32_t g_guidedCount, g_poolCounter, g_guidedLogged;
static uintptr_t g_pool;
static Flyer g_flyers[MAX_FLYERS];
static uint32_t g_flyerCount;
/* What spawned this mission, one log line for each new kind (so a flyer the list above misses shows its resource). */
#define MAX_KINDS 96
static uint64_t g_kinds[MAX_KINDS];
static uint32_t g_kindCount;
static float g_nextStatus;
static float g_nextShot, g_nextLookup;
static uint32_t g_pod;
static int g_turretsOn;                  /* the turrets have been set up for this hold */
static uint32_t g_rockets;               /* rockets fired this test */
static int g_lookupFailLogged;
static float g_shipScale;                /* its scale: 1 for the frigate, PELICAN_SCALE for the stand-in */
static uint32_t g_effects[MAX_EFFECTS];  /* the running jump's effects' handles, 0 for none */
static float g_jumpStart;                /* when the running jump started */
static int g_jumping;                    /* 1 jump in, 2 jump out, 0 none */
static int g_shipDone;                   /* the running jump has spawned the ship (jump in) or removed it (jump out) */
static int g_outDone;                    /* this slot's jump out has started */

static int HasApi(size_t end) { return g_hf->size >= end; }
#define HAS(field) HasApi(offsetof(HfApi, field) + sizeof g_hf->field)

static uint32_t Spawn(HfMod* mod, uint64_t resource, const float* at, float scale, const char* what)
{
    HfFn_CanGetResource canGet = hf_fn_CanGetResource(mod);
    HfFn_MainWorld mainWorld = hf_fn_MainWorld(mod);
    HfFn_WorldSpawnUnit spawn = hf_fn_WorldSpawnUnit(mod);
    HfFn_UnitSetLocalScale setScale = hf_fn_UnitSetLocalScale(mod);
    if (canGet == NULL || mainWorld == NULL || spawn == NULL || setScale == NULL)
    {
        g_hf->log(mod, "  %s: a game function is missing", what);
        return 0;
    }
    if (!canGet(UNIT_TYPE, resource))
    {
        g_hf->log(mod, "  %s: its unit is not loaded", what);
        return 0;
    }
    void* world = mainWorld();
    float pose[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, at[0], at[1], at[2], 1};
    uint64_t name = 0;
    void* unit = world ? spawn(world, &resource, &name, pose, 0, 0, 1, 0) : NULL;
    if (unit == NULL)
    {
        g_hf->log(mod, "  %s did not spawn", what);
        return 0;
    }
    uint32_t handle = *(uint32_t*)((uint8_t*)unit + 0x08);
    float scale3[3] = {scale, scale, scale};
    setScale(handle, 0, scale3);
    return handle;
}

static void SetScale3(HfMod* mod, uint32_t handle, const float* scale3)
{
    HfFn_UnitSetLocalScale setScale = hf_fn_UnitSetLocalScale(mod);
    if (handle != 0 && setScale != NULL) setScale(handle, 0, scale3);
}

/* The ship's scale on each axis t seconds into a jump: each axis swings on its own phase, so it squashes one way as it
 * stretches another. Leaving (kind 2), the swing grows as the ship shrinks to nothing at SHIP_AT; arriving (kind 1), it
 * is whole at SHIP_AT and the swing dies away. Returns 0 outside those times. */
static int ShipWobble(int kind, float t, float* scale3)
{
    float size, swing;
    if (kind == 2)
    {
        float k = (t - (SHIP_AT - SHRINK_SECONDS)) / SHRINK_SECONDS; /* 0 -> 1 over the shrink */
        if (k < 0.0f || k > 1.0f) return 0;
        size = 1.0f - k * k;                        /* slow at first, then gone */
        swing = 0.08f + 0.3f * k;
    }
    else
    {
        float k = (t - SHIP_AT) / SETTLE_SECONDS;   /* 0 -> 1 over the settle */
        if (k < 0.0f || k > 1.0f) return 0;
        size = 1.0f;
        swing = 0.25f * (1.0f - k) * (1.0f - k);
    }
    float w = 6.2831853f * WOBBLE_HZ * t;
    const float phase[3] = {0.0f, 2.1f, 4.2f};
    for (int i = 0; i < 3; i++)
    {
        float v = g_shipScale * size * (1.0f + swing * sinf(w + phase[i]));
        scale3[i] = v > 0.01f ? v : 0.01f;
    }
    return 1;
}

/* The ship and its glow, together. */
static void ShipScale3(HfMod* mod, const float* scale3)
{
    SetScale3(mod, g_ship, scale3);
    SetScale3(mod, g_glow, scale3);
}

static void SetScale(HfMod* mod, uint32_t handle, float scale)
{
    HfFn_UnitSetLocalScale setScale = hf_fn_UnitSetLocalScale(mod);
    float scale3[3] = {scale, scale, scale};
    if (handle != 0 && setScale != NULL) setScale(handle, 0, scale3);
}

static void Remove(HfMod* mod, uint32_t* handle)
{
    if (*handle == 0) return;
    HfFn_UnitFromHandle fromHandle = hf_fn_UnitFromHandle(mod);
    HfFn_WorldDestroyUnit destroy = hf_fn_WorldDestroyUnit(mod);
    void* unit = fromHandle ? fromHandle(*handle) : NULL;
    if (unit != NULL && destroy != NULL) destroy(*(void**)((uint8_t*)unit + 0x18), unit);
    *handle = 0;
}

static void RemoveEffects(HfMod* mod)
{
    for (int i = 0; i < MAX_EFFECTS; i++) Remove(mod, &g_effects[i]);
}

/* The effects' scale t seconds into a jump: an eased burst to 1, a slow hold to HOLD_SCALE, then a swell to END_SCALE. */
static float EffectScale(float t)
{
    if (t < OPEN_SECONDS)
    {
        float k = t / OPEN_SECONDS;
        k = 1.0f - (1.0f - k) * (1.0f - k) * (1.0f - k); /* fast, then settling */
        return 0.02f + 0.98f * k;
    }
    t -= OPEN_SECONDS;
    if (t < HOLD_SECONDS) return 1.0f + (HOLD_SCALE - 1.0f) * t / HOLD_SECONDS;
    float k = (t - HOLD_SECONDS) / FADE_SECONDS;
    if (k > 1.0f) k = 1.0f;
    return HOLD_SCALE + (END_SCALE - HOLD_SCALE) * k;
}

#define JUMP_SECONDS (OPEN_SECONDS + HOLD_SECONDS + FADE_SECONDS)

static void TurretsOff(HfMod* mod);

static void StartJump(HfMod* mod, int kind)
{
    const Variant* v = &g_variants[g_slot];
    RemoveEffects(mod);
    int missing = 0;
    for (int i = 0; i < MAX_EFFECTS && v->effects[i] != NULL; i++)
    {
        g_effects[i] = Spawn(mod, v->hashes[i], g_hold, 0.02f, v->effects[i]);
        if (g_effects[i] == 0) missing++;
    }
    if (kind == 2) TurretsOff(mod);
    g_jumping = kind;
    g_jumpStart = g_now;
    g_shipDone = 0;
    g_hf->log(mod, "  jump %s%s", kind == 1 ? "in" : "out", missing ? " (an effect did not spawn: see above)" : "");
}

static void FindMounts(HfMod* mod);

/* The frigate if its model is loaded, else the Pelican stand-in. */
static void SpawnShip(HfMod* mod)
{
    HfFn_CanGetResource canGet = hf_fn_CanGetResource(mod);
    uint64_t frigate = g_hf->resource_hash(FRIGATE);
    if (canGet != NULL && canGet(UNIT_TYPE, frigate))
    {
        g_shipScale = 1.0f;
        g_ship = Spawn(mod, frigate, g_hold, g_shipScale, "frigate");
        if (g_ship != 0)
        {
            g_isFrigate = 1;
            g_glow = Spawn(mod, g_hf->resource_hash(GLOW), g_hold, g_shipScale, "engine glow");
            g_hf->log(mod, "  the frigate is here%s", g_glow ? ", engines glowing" : "");
            FindMounts(mod);
        }
        return;
    }
    g_hf->log(mod, "  the frigate's model is not loaded: the Pelican stands in");
    g_isFrigate = 0;
    g_shipScale = PELICAN_SCALE;
    g_ship = Spawn(mod, PELICAN_UNIT, g_hold, g_shipScale, "Pelican");
}

static float ShipZ(void) { return g_hold[2] + BOB_METRES * sinf(6.2831853f * g_now / BOB_SECONDS); }

static void RemoveShip(HfMod* mod);

/* Keeps the ship at its place, rising and falling a little, every frame: a unit with no physics of its own could drift. */
static void HoldShip(HfMod* mod)
{
    HfFn_UnitTeleportLocalPosition teleport = hf_fn_UnitTeleportLocalPosition(mod);
    if (g_ship == 0 || teleport == NULL) return;
    float at[3] = {g_hold[0], g_hold[1], ShipZ()};
    teleport(g_ship, 0, at);
    if (g_glow != 0) teleport(g_glow, 0, at);
}

static void RemoveShip(HfMod* mod)
{
    Remove(mod, &g_ship);
    Remove(mod, &g_glow);
    g_isFrigate = 0;
}

/* ---- The turrets ------------------------------------------------------------------------------------------------- */

static int IsFlyer(uint64_t resource)
{
    for (size_t i = 0; i < sizeof FLYERS / sizeof FLYERS[0]; i++)
        if (FLYERS[i] == resource) return 1;
    return 0;
}

static const char* FlyerName(uint64_t resource)
{
    for (size_t i = 0; i < sizeof FLYERS / sizeof FLYERS[0]; i++)
        if (FLYERS[i] == resource) return FLYER_NAMES[i];
    return resource == 0 ? "dropship (squad transport)" : "?";
}

static void Spawned(HfMod* mod, const HfSpawnEvent* event, void* user)
{
    g_seen[event->entity % SEEN_SLOTS].entity = event->entity;
    g_seen[event->entity % SEEN_SLOTS].resource = event->resource;
    uint32_t k = 0;
    while (k < g_kindCount && g_kinds[k] != event->resource) k++;
    if (k == g_kindCount && g_kindCount < MAX_KINDS)
    {
        g_kinds[g_kindCount++] = event->resource;
        g_hf->log(mod, "spawned, a new kind this mission: %016llx%s (entity %u)", (unsigned long long)event->resource,
            IsFlyer(event->resource) ? " - a flyer" : "", event->entity);
    }
    if (!IsFlyer(event->resource) || g_flyerCount >= MAX_FLYERS) return;
    for (uint32_t i = 0; i < g_flyerCount; i++)
        if (g_flyers[i].entity == event->entity) return;
    Flyer* f = &g_flyers[g_flyerCount++];
    memset(f, 0, sizeof *f);
    f->entity = event->entity;
    f->resource = event->resource;
    g_hf->log(mod, "flyer spawned: %s, entity %u (%u tracked)", FlyerName(event->resource), event->entity, g_flyerCount);
}

static void Killed(HfMod* mod, const HfKillEvent* event, void* user)
{
    for (uint32_t i = 0; i < g_flyerCount; i++)
        if (g_flyers[i].entity == event->victim)
        {
            g_hf->log(mod, "flyer down: %s, entity %u (%u rockets fired so far)", FlyerName(g_flyers[i].resource),
                event->victim, g_rockets);
            g_dead[g_deadNext++ % DEAD_SLOTS] = event->victim;
            g_flyers[i] = g_flyers[--g_flyerCount];
            return;
        }
}

static void MissionStarted(HfMod* mod, const HfStateEvent* event, void* user)
{
    g_flyerCount = 0;
    g_kindCount = 0;
    memset(g_seen, 0, sizeof g_seen);
    memset(g_dead, 0, sizeof g_dead);
}

static int ReadMem(uintptr_t address, void* out, size_t size)
{
    return address >= 0x10000 && g_hf->read(address, out, size) == 0;
}

/* The enemy dropships, from the SquadTransportManager's map of entities (entity u32, index u32 entries; the map's
 * capacity 8 bytes after its pointer, its empty key 0xC after). A dropship the spawn event did not name is added here,
 * and one that has left the map (flown off) is dropped. */
static void FindDropships(HfMod* mod)
{
    static int failLogged;
    HfSquadTransportManager* squads = hf_global_SquadTransportManager(mod);
    uintptr_t base = (uintptr_t)squads, entries = 0;
    uint32_t capacity = 0, empty = 0;
    if (squads == NULL || !ReadMem(base + 0x20, &entries, 8) || !ReadMem(base + 0x28, &capacity, 4) ||
        !ReadMem(base + 0x2C, &empty, 4) || capacity > 65536)
    {
        if (!failLogged) g_hf->log(mod, "the SquadTransportManager could not be read: dropships come from spawn events only");
        failLogged = 1;
        return;
    }
    static uint32_t map[2 * 4096];
    if (capacity > 4096) capacity = 4096;
    if (capacity == 0 || entries < 0x10000 || !ReadMem(entries, map, (size_t)capacity * 8)) capacity = 0;
    for (uint32_t i = 0; i < g_flyerCount;)
    {
        int still = !g_flyers[i].fromSquads;
        for (uint32_t e = 0; e < capacity && !still; e++)
            if (map[2 * e] == g_flyers[i].entity) still = 1;
        if (still) { i++; continue; }
        g_hf->log(mod, "dropship %u has left the squad transports", g_flyers[i].entity);
        g_flyers[i] = g_flyers[--g_flyerCount];
    }
    for (uint32_t e = 0; e < capacity; e++)
    {
        uint32_t entity = map[2 * e];
        if (entity == empty || entity == 0 || g_flyerCount >= MAX_FLYERS) continue;
        uint32_t i = 0;
        while (i < g_flyerCount && g_flyers[i].entity != entity) i++;
        if (i < g_flyerCount) continue;
        int dead = 0;
        for (uint32_t d = 0; d < DEAD_SLOTS; d++) dead |= g_dead[d] == entity;
        if (dead) continue;
        /* What it spawned as: a known flyer, or not seen (spawned before the mod listened) counts as a dropship.
         * Anything else in the squad transports is not one of ours. */
        uint64_t resource = g_seen[entity % SEEN_SLOTS].entity == entity ? g_seen[entity % SEEN_SLOTS].resource : 0;
        if (resource != 0 && !IsFlyer(resource))
        {
            static uint32_t skipped[16];
            int known = 0;
            for (int q = 0; q < 16; q++) known |= skipped[q] == entity;
            if (!known)
            {
                static int n;
                skipped[n++ % 16] = entity;
                g_hf->log(mod, "squad transport %u is %016llx, not a flyer in the list: left alone", entity,
                    (unsigned long long)resource);
            }
            continue;
        }
        Flyer* f = &g_flyers[g_flyerCount++];
        memset(f, 0, sizeof *f);
        f->entity = entity;
        f->resource = resource;
        f->fromSquads = 1;
        g_hf->log(mod, "%s found in the squad transports: entity %u (%u tracked)", FlyerName(resource), entity, g_flyerCount);
    }
}

/* Where each tracked flyer is, from the MotionManager: its live indexes name their entities, and each index has a
 * position. A flyer not found there keeps found = 0 (logged once a test: then the turrets have nothing to aim at). */
static void LookUpFlyers(HfMod* mod)
{
    for (uint32_t i = 0; i < g_flyerCount; i++) g_flyers[i].found = 0;
    if (g_flyerCount == 0) return;
    HfMotionManager* motion = hf_global_MotionManager(mod);
    uintptr_t base = (uintptr_t)motion;
    uint32_t count = 0;
    uintptr_t descriptors = 0, positions = 0;
    if (motion == NULL || !ReadMem(base + 0x4880, &count, 4) || !ReadMem(base + 0x48B8, &descriptors, 8) ||
        !ReadMem(base + 0x48D0, &positions, 8) || count > 65536)
    {
        if (!g_lookupFailLogged) g_hf->log(mod, "the MotionManager could not be read: the turrets cannot aim");
        g_lookupFailLogged = 1;
        return;
    }
    static uintptr_t list[8192];
    if (count > 8192) count = 8192;
    if (!ReadMem(descriptors, list, (size_t)count * 8)) return;
    uint32_t left = g_flyerCount;
    for (uint32_t index = 0; index < count && left > 0; index++)
    {
        uint8_t d[0x18];
        if (!ReadMem(list[index], d, sizeof d)) continue;
        uint32_t entity = *(uint32_t*)(d + 0x08);
        if (!(*(uint32_t*)(d + 0x14) & 1u)) continue;
        for (uint32_t i = 0; i < g_flyerCount; i++)
        {
            if (g_flyers[i].entity != entity || g_flyers[i].found) continue;
            float at[3];
            if (ReadMem(positions + (uintptr_t)index * 0xA4, at, sizeof at) && isfinite(at[0]) && isfinite(at[2]))
            {
                Flyer* f = &g_flyers[i];
                float dt = g_now - f->seenAt;
                if (f->moved >= 0 && f->seenAt > 0 && dt > 0.05f && dt < 2.0f)
                    for (int c = 0; c < 3; c++)
                    {
                        float v = (at[c] - f->at[c]) / dt;
                        f->vel[c] = f->moved ? 0.5f * f->vel[c] + 0.5f * v : v; /* smoothed */
                    }
                if (f->seenAt > 0) f->moved = 1;
                f->seenAt = g_now;
                memcpy(g_flyers[i].at, at, sizeof at);
                g_flyers[i].found = 1;
                left--;
            }
        }
    }
    if (left > 0 && !g_lookupFailLogged)
    {
        g_hf->log(mod, "%u of %u tracked flyers are not in the MotionManager (of %u indexes): they cannot be aimed at",
            left, g_flyerCount, count);
        g_lookupFailLogged = 1;
    }
}

static void MeasureHull(void);
static void TurretsOn(HfMod* mod)
{
    /* No HellForge homing rule: one steers every rocket of the type onto whatever enemy is nearest its path, ground
     * enemies too (0.9.2). GuideRockets steers the turrets' own rockets onto their own targets instead. */
    if (g_turretsOn) return;
    g_turretsOn = 1;
    MeasureHull();
    HfFn_ProjectileInfoOf info = hf_fn_ProjectileInfoOf(mod);
    uintptr_t row = info != NULL ? (uintptr_t)info(HF_PROJECTILE_AMLS4X_ROCKET_SENTRY) : 0;
    float speed = 0, gravity = 0;
    if (row != 0 && ReadMem(row + 0x20, &speed, 4) && ReadMem(row + 0x2C, &gravity, 4) && isfinite(speed) &&
        speed > 20.0f && speed < 3000.0f)
    {
        g_rocketSpeed = speed;
        g_rocketDrop = isfinite(gravity) && gravity > 0.0f && gravity < 5.0f ? 9.81f * gravity : 0.0f;
        g_hf->log(mod, "  turrets on: rockets fly at %.0f m/s, falling %.1f m/s2", (double)g_rocketSpeed, (double)g_rocketDrop);
    }
    else
        g_hf->log(mod, "  turrets on: the rocket's row could not be read; guided all the same (%.0f m/s assumed)", (double)g_rocketSpeed);
}
static void TurretsOff(HfMod* mod)
{
    g_turretsOn = 0;
}
/* ---- Turning the weapons ------------------------------------------------------------------------------------------ */

/* MurmurHash64A, the engine's name hash: a node's name is its high 32 bits (IdString32). */
static uint64_t Murmur64(const char* text)
{
    const uint64_t m = 0xc6a4a7935bd1e995ull;
    const int r = 47;
    size_t len = strlen(text);
    uint64_t h = 0 ^ (len * m);
    const unsigned char* data = (const unsigned char*)text;
    size_t blocks = len / 8;
    for (size_t i = 0; i < blocks; i++)
    {
        uint64_t k;
        memcpy(&k, data + i * 8, 8);
        k *= m; k ^= k >> r; k *= m;
        h ^= k; h *= m;
    }
    const unsigned char* tail = data + blocks * 8;
    switch (len & 7)
    {
    case 7: h ^= (uint64_t)tail[6] << 48; /* fall through */
    case 6: h ^= (uint64_t)tail[5] << 40; /* fall through */
    case 5: h ^= (uint64_t)tail[4] << 32; /* fall through */
    case 4: h ^= (uint64_t)tail[3] << 24; /* fall through */
    case 3: h ^= (uint64_t)tail[2] << 16; /* fall through */
    case 2: h ^= (uint64_t)tail[1] << 8;  /* fall through */
    case 1: h ^= (uint64_t)tail[0]; h *= m;
    }
    h ^= h >> r; h *= m; h ^= h >> r;
    return h;
}

static int NodeOf(HfMod* mod, const char* name)
{
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_MurmurHash64A engineHash = hf_fn_MurmurHash64A(mod);   /* the engine's own, else ours */
    uint64_t full = engineHash ? engineHash(name, (int32_t)strlen(name), 0) : Murmur64(name);
    uint32_t id = (uint32_t)(full >> 32);
    if (has == NULL || node == NULL || g_ship == 0 || !(has(g_ship, id) & 0xFF)) return -1;
    return (int)node(g_ship, id);
}

static void FindMounts(HfMod* mod)
{
    int found = 0;
    for (int k = 0; k < 2; k++)
    {
        Mount* list[2] = {&g_turrets[k], &g_cannons[k]};
        for (int j = 0; j < 2; j++)
        {
            Mount* w = list[j];
            w->yawNode = NodeOf(mod, w->yaw);
            w->pitchNode = NodeOf(mod, w->pitch);
            w->yawNow = w->pitchNow = 0.0f;
            found += (w->yawNode >= 0) + (w->pitchNode >= 0);
        }
    }
    g_hf->log(mod, "  weapon joints found: %d of 8 (turret l %d/%d, r %d/%d; cannon l %d/%d, r %d/%d)", found,
        g_turrets[0].yawNode, g_turrets[0].pitchNode, g_turrets[1].yawNode, g_turrets[1].pitchNode,
        g_cannons[0].yawNode, g_cannons[0].pitchNode, g_cannons[1].yawNode, g_cannons[1].pitchNode);
}

static float Approach(float now, float want, float step)
{
    if (want > now + step) return now + step;
    if (want < now - step) return now - step;
    return want;
}

/* Turns a mount toward (yaw, pitch) at most at its speeds this frame, and sets its joints. */
static void Slew(HfMod* mod, Mount* w, float yaw, float pitch, float dt, float yawSpeed, float pitchSpeed)
{
    HfFn_UnitSetLocalRotation rotate = hf_fn_UnitSetLocalRotation(mod);
    w->yawNow = Approach(w->yawNow, yaw, yawSpeed * dt);
    w->pitchNow = Approach(w->pitchNow, pitch, pitchSpeed * dt);
    if (rotate == NULL || g_ship == 0) return;
    if (w->yawNode >= 0)
    {
        float q[4] = {0.0f, 0.0f, sinf(0.5f * w->yawNow), cosf(0.5f * w->yawNow)};
        rotate(g_ship, w->yawNode, q);
    }
    if (w->pitchNode >= 0)
    {
        float q[4] = {sinf(0.5f * w->pitchNow), 0.0f, 0.0f, cosf(0.5f * w->pitchNow)};
        rotate(g_ship, w->pitchNode, q);
    }
}

/* A point on a mount, given relative to its pitch joint at rest, in the world as the mount points now. */
static void MountPoint(const Mount* w, const float* local, float* out)
{
    float cp = cosf(w->pitchNow), sp = sinf(w->pitchNow), cy = cosf(w->yawNow), sy = sinf(w->yawNow);
    float x = local[0], y = local[1] * cp - local[2] * sp, z = local[1] * sp + local[2] * cp; /* tilt about x */
    float wx = x * cy - y * sy, wy = x * sy + y * cy;                                          /* turn about z */
    out[0] = g_hold[0] + w->pitchAt[0] + wx;
    out[1] = g_hold[1] + w->pitchAt[1] + wy;
    out[2] = ShipZ() + w->pitchAt[2] + z;
}

/* The lowest tilt at which turret k's rockets clear the ship, turned to yaw (radians, + to port): TURRET_ARC's bin. */
static float ArcLimit(int k, float yaw)
{
    float turns = (yaw + 3.14159265f) / 6.2831853f;
    turns -= floorf(turns);
    int bin = (int)(turns * TURRET_ARC_BINS);
    if (bin < 0) bin = 0;
    if (bin >= TURRET_ARC_BINS) bin = TURRET_ARC_BINS - 1;
    return TURRET_ARC[k][bin];
}

/* The hull's columns (HULL_GRID): the column a point (world) is over, and whether the point is in its span. */
static const signed char* HullColumn(const float* at, float* z)
{
    int i = (int)floorf(at[0] - g_hold[0] - HULL_GRID_X0), j = (int)floorf(at[1] - g_hold[1] - HULL_GRID_Y0);
    if (i < 0 || i >= HULL_GRID_NX || j < 0 || j >= HULL_GRID_NY || HULL_GRID[0][j][i] == 127) return NULL;
    *z = (at[2] - ShipZ()) * 2.0f;
    return &HULL_GRID[0][j][i];
}
static int InHull(const float* at)
{
    float z;
    const signed char* c = HullColumn(at, &z);
    return c && z > c[0] && z < c[HULL_GRID_NY * HULL_GRID_NX];
}
/* Over the deck (above the bottom of the ship there): a rocket flies straight there, as its launch was clear. */
static int OverHull(const float* at)
{
    float z;
    const signed char* c = HullColumn(at, &z);
    return c && z > c[0];
}
/* How far (up to `far` metres) a rocket at `at` can go along the unit heading `dir` before it is in the hull. */
static float ClearFor(const float* at, const float* dir, float far)
{
    for (float d = 0.5f; d <= far; d += 0.5f)
    {
        float p[3] = {at[0] + dir[0] * d, at[1] + dir[1] * d, at[2] + dir[2] * d};
        if (InHull(p)) return d;
    }
    return far;
}
/* The hull's keel (its lowest point, metres from the ship's origin) and each row's half width, from HULL_GRID. */
static float g_keel = 1.0f, g_rowHalfWidth[HULL_GRID_NY];
static void MeasureHull(void)
{
    g_keel = 1.0f;
    for (int j = 0; j < HULL_GRID_NY; j++)
    {
        g_rowHalfWidth[j] = 0;
        for (int i = 0; i < HULL_GRID_NX; i++)
            if (HULL_GRID[0][j][i] != 127)
            {
                float x0 = fabsf((float)(HULL_GRID_X0 + i)), x1 = fabsf(HULL_GRID_X0 + i + 1.0f);
                g_rowHalfWidth[j] = fmaxf(g_rowHalfWidth[j], fmaxf(x0, x1));
                g_keel = fminf(g_keel, HULL_GRID[0][j][i] * 0.5f);
            }
    }
}
/* Where a rocket at `at` heads for target `to`: straight there unless the hull is in the way; then first out past the
 * hull's side (the side it is on) and below the keel, from where the way up to a flyer under the ship is clear. */
static void AimPoint(const float* at, const float* to, float side, float* aim)
{
    memcpy(aim, to, 12);
    float d = sqrtf((to[0] - at[0]) * (to[0] - at[0]) + (to[1] - at[1]) * (to[1] - at[1]) + (to[2] - at[2]) * (to[2] - at[2]));
    int n = (int)(d / 0.7f), blocked = 0;
    for (int k = 1; k < n && !blocked; k++)
    {
        float t = (float)k / n, p[3] = {at[0] + (to[0] - at[0]) * t, at[1] + (to[1] - at[1]) * t, at[2] + (to[2] - at[2]) * t};
        blocked = InHull(p);
    }
    if (!blocked || at[2] - ShipZ() < g_keel - 2.0f) return;
    float x = at[0] - g_hold[0];
    if (fabsf(x) >= 1.0f) side = x > 0 ? 1.0f : -1.0f;
    int j = (int)floorf(at[1] - g_hold[1] - HULL_GRID_Y0);
    float half = 0;
    for (int r = j - 3; r <= j + 3; r++)
        if (r >= 0 && r < HULL_GRID_NY) half = fmaxf(half, g_rowHalfWidth[r]);
    aim[0] = g_hold[0] + side * (half + 6.0f);
    aim[1] = at[1];
    aim[2] = ShipZ() + g_keel - 6.0f;
}

/* Where a tracked flyer is now (found by the last lookup); 0 when it is not. */
static int FlyerAt(uint32_t entity, float* at)
{
    for (uint32_t i = 0; i < g_flyerCount; i++)
        if (g_flyers[i].entity == entity && g_flyers[i].found)
        {
            memcpy(at, g_flyers[i].at, 12);
            at[2] += 1.0f;
            return 1;
        }
    return 0;
}

/* Turns v towards `to` by at most `angle` radians, keeping its length (as HellForge's own homing does). */
static void TurnTowards(float* v, const float* to, float angle)
{
    float speed = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), length = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    if (speed < 1e-3f || length < 1e-3f) return;
    float a[3] = {v[0] / speed, v[1] / speed, v[2] / speed}, b[3] = {to[0] / length, to[1] / length, to[2] / length};
    float cosine = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    cosine = cosine > 1 ? 1 : cosine < -1 ? -1 : cosine;
    float between = acosf(cosine);
    if (between < 0.001f) return;
    float t = angle >= between ? 1.0f : angle / between, sn = sinf(between);
    float wa = sn > 1e-4f ? sinf((1 - t) * between) / sn : 1 - t, wb = sn > 1e-4f ? sinf(t * between) / sn : t;
    for (int k = 0; k < 3; k++) v[k] = (wa * a[k] + wb * b[k]) * speed;
}

/* The projectile pool (HellForge's actions.c reads it the same way): +0x28 running, +0x30 the count of shots fired
 * (slot = count & 0x7FF), per slot its flags at +0x203C (u16: 2 in flight, 1 ended), its flight at +0x3040 (0x70 bytes:
 * position, velocity at +0x0C, distance flown at +0x30) and its type at +0xE5040. */
static void GuideRockets(HfMod* mod, float dt)
{
    HfProjectileSystem* system = hf_global_ProjectileSystem(mod);
    uintptr_t pool = (uintptr_t)system;
    uint8_t running = 0;
    uint32_t counter = 0;
    if (pool == 0 || !ReadMem(pool + 0x28, &running, 1) || running != 1 || !ReadMem(pool + 0x30, &counter, 4))
    {
        g_guidedCount = 0;
        g_pool = 0;
        return;
    }
    if (g_pool != pool) { g_pool = pool; g_poolCounter = counter; }
    /* new shots: ours are the rocket's type, near a rack that asked for one in the last second */
    uint32_t n = counter - g_poolCounter, from = g_poolCounter;
    g_poolCounter = counter;
    if (n > 64) { from += n - 64; n = 64; }
    for (uint32_t i = 0; i < n && g_guidedCount > 0; i++)
    {
        int slot = (int)((from + i) & 0x7FF);
        uint32_t type = 0;
        float at[3];
        if (!ReadMem(pool + 0xE5040 + (uintptr_t)slot * 4, &type, 4) || type != HF_PROJECTILE_AMLS4X_ROCKET_SENTRY ||
            !ReadMem(pool + 0x3040 + (uintptr_t)slot * 0x70, at, 12))
            continue;
        for (uint32_t g = 0; g < g_guidedCount; g++)
        {
            Guided* r = &g_guided[g];
            float dx = at[0] - r->muzzle[0], dy = at[1] - r->muzzle[1], dz = at[2] - r->muzzle[2];
            if (r->slot >= 0 || g_now - r->since > 1.0f || dx * dx + dy * dy + dz * dz > 15.0f * 15.0f) continue;
            r->slot = slot;
            r->since = g_now;
            if (g_guidedLogged < 3)
            {
                g_guidedLogged++;
                g_hf->log(mod, "  a rocket is in the pool's slot %d: guided onto entity %u", slot, r->target);
            }
            break;
        }
    }
    for (uint32_t g = 0; g < g_guidedCount;)
    {
        Guided* r = &g_guided[g];
        uintptr_t flight = pool + 0x3040 + (uintptr_t)r->slot * 0x70;
        uint16_t flags = 0;
        uint32_t type = 0;
        float f[13], aim[3];
        int live = r->slot >= 0 && g_now - r->since < GUIDE_SECONDS && ReadMem(pool + 0x203C + (uintptr_t)r->slot * 2, &flags, 2) &&
            (flags & 2) && !(flags & 1) && ReadMem(pool + 0xE5040 + (uintptr_t)r->slot * 4, &type, 4) &&
            type == HF_PROJECTILE_AMLS4X_ROCKET_SENTRY && ReadMem(flight, f, sizeof f) && isfinite(f[0]) && isfinite(f[3]);
        if (r->slot < 0 && g_now - r->since < 1.0f) { g++; continue; }   /* asked for, not in the pool yet */
        if (!live) { *r = g_guided[--g_guidedCount]; continue; }
        g++;
        if (f[12] < GUIDE_ARM || !FlyerAt(r->target, aim) || OverHull(f)) continue;
        float speed = sqrtf(f[3] * f[3] + f[4] * f[4] + f[5] * f[5]);
        if (speed < 1.0f) continue;
        float goal[3];
        AimPoint(f, aim, r->side, goal);
        float a[3] = {f[3] / speed, f[4] / speed, f[5] / speed}, want[3] = {goal[0] - f[0], goal[1] - f[1], goal[2] - f[2]};
        float wl = sqrtf(want[0] * want[0] + want[1] * want[1] + want[2] * want[2]);
        if (wl < 0.01f) continue;
        for (int k = 0; k < 3; k++) want[k] /= wl;
        /* headings it can take now: turned towards the goal, turned as far as it may in 12 directions, or straight on;
         * the one nearest the goal whose next GUIDE_LOOK seconds are clear of the hull, else the one clear longest */
        float turn = GUIDE_TURN * (dt > 0 && dt < 0.1f ? dt : 1.0f / 60.0f), heads[14][3], r1[3], r2[3];
        memcpy(heads[0], a, 12);
        TurnTowards(heads[0], want, turn);
        if (fabsf(a[2]) < 0.99f) { r1[0] = a[1]; r1[1] = -a[0]; r1[2] = 0; }   /* a x up */
        else { r1[0] = 1; r1[1] = 0; r1[2] = 0; }
        float rl = sqrtf(r1[0] * r1[0] + r1[1] * r1[1] + r1[2] * r1[2]);
        for (int k = 0; k < 3; k++) r1[k] /= rl;
        r2[0] = r1[1] * a[2] - r1[2] * a[1]; r2[1] = r1[2] * a[0] - r1[0] * a[2]; r2[2] = r1[0] * a[1] - r1[1] * a[0];
        for (int h = 0; h < 12; h++)
        {
            float ang = 6.2831853f * h / 12, cs = cosf(ang), sn = sinf(ang);
            for (int k = 0; k < 3; k++) heads[1 + h][k] = a[k] * cosf(turn) + (cs * r1[k] + sn * r2[k]) * sinf(turn);
        }
        memcpy(heads[13], a, 12);
        int used[14] = {0}, pick = -1;
        float far = speed * GUIDE_LOOK, longest = -1;
        for (int round = 0; round < 14; round++)
        {
            int h = -1;
            float best = -2;
            for (int c = 0; c < 14; c++)
            {
                float dot = heads[c][0] * want[0] + heads[c][1] * want[1] + heads[c][2] * want[2];
                if (!used[c] && dot > best) { best = dot; h = c; }
            }
            used[h] = 1;
            float clear = ClearFor(f, heads[h], far);
            if (clear >= far) { pick = h; break; }
            if (clear > longest) { longest = clear; pick = h; }
        }
        float v[3] = {heads[pick][0] * speed, heads[pick][1] * speed, heads[pick][2] * speed};
        memcpy((void*)(flight + 0x0C), v, 12);
    }
}

/* Asks for a rocket from a rack, to be guided onto entity `target`. */
static int FireGuided(HfMod* mod, const float* muzzle, const float* dir, uint32_t target, float side)
{
    int r = g_hf->spawn_projectile(mod, HF_PROJECTILE_AMLS4X_ROCKET_SENTRY, muzzle, dir);
    if (r == HF_ACT_REQUESTED || r == HF_ACT_DONE)
    {
        if (g_guidedCount >= MAX_GUIDED) g_guided[0] = g_guided[--g_guidedCount];
        Guided* gd = &g_guided[g_guidedCount++];
        gd->slot = -1;
        gd->target = target;
        gd->since = g_now;
        memcpy(gd->muzzle, muzzle, 12);
        gd->side = side;
    }
    return r;
}

/* Each turret turns to the nearest flyer in range and, once it is on target, fires its racks in turn every
 * AA_INTERVAL. With nothing to shoot at, it turns back to face forward. Only while the frigate holds. */
static void RunTurrets(HfMod* mod, float dt)
{
    if (!g_isFrigate || g_ship == 0 || g_jumping) return;
    if (HAS(spawn_projectile)) TurretsOn(mod);
    if (g_now >= g_nextLookup)
    {
        g_nextLookup = g_now + AA_LOOKUP;
        FindDropships(mod);
        LookUpFlyers(mod);
    }
    if (g_now >= g_nextStatus)
    {
        g_nextStatus = g_now + 5.0f;
        uint32_t found = 0;
        float nearest = 1e9f;
        for (uint32_t i = 0; i < g_flyerCount; i++)
        {
            if (!g_flyers[i].found) continue;
            found++;
            float dx = g_flyers[i].at[0] - g_hold[0], dy = g_flyers[i].at[1] - g_hold[1], dz = g_flyers[i].at[2] - ShipZ();
            float d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (d < nearest) nearest = d;
        }
        if (found) g_hf->log(mod, "  flyers: %u tracked, %u located, the nearest %.0f m from the ship (range %.0f)",
            g_flyerCount, found, (double)nearest, (double)AA_RANGE);
        else g_hf->log(mod, "  flyers: %u tracked, none located", g_flyerCount);
    }
    for (int k = 0; k < 2; k++)
    {
        Mount* w = &g_turrets[k];
        float pivot[3] = {g_hold[0] + w->pitchAt[0], g_hold[1] + w->pitchAt[1], ShipZ() + w->pitchAt[2]};
        /* The nearest flyer in range. The turret faces it as far as the hull lets it: a target below the hull's edge
         * gets the lowest tilt that clears the ship, and the guided rocket curves down onto it once it is clear. */
        int best = -1;
        float bestD = AA_RANGE, bestYaw = 0, bestPitch = 0, bestRaw = 0;
        for (uint32_t i = 0; i < g_flyerCount; i++)
        {
            const Flyer* f = &g_flyers[i];
            if (!f->found) continue;
            float dx = f->at[0] - pivot[0], dy = f->at[1] - pivot[1], dz = f->at[2] + 1.0f - pivot[2];
            float d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (d >= bestD || d < 8.0f) continue;
            float yaw = atan2f(-dx, dy), pitch = atan2f(dz, sqrtf(dx * dx + dy * dy)), raw = pitch;
            if (pitch < ArcLimit(k, yaw))
            {
                /* the hull hides it: launch the clear way nearest to it (for one under the ship, out and down over
                 * this turret's own side), and the rocket curves onto it */
                float to[3] = {dx / d, dy / d, dz / d}, bestDot = -2.0f;
                for (int b = 0; b < TURRET_ARC_BINS; b++)
                {
                    float lowest = TURRET_ARC[k][b];
                    if (lowest > 8.0f) continue;
                    float y = -3.14159265f + (b + 0.5f) * 6.2831853f / TURRET_ARC_BINS, p = raw < lowest ? lowest : raw;
                    if (p > TURRET_PITCH_MAX) continue;
                    float dot = -cosf(p) * sinf(y) * to[0] + cosf(p) * cosf(y) * to[1] + sinf(p) * to[2];
                    if (dot > bestDot) { bestDot = dot; yaw = y; pitch = p; }
                }
                if (bestDot < 0.0f) continue;                  /* nothing clear within 90 degrees of it */
            }
            if (pitch > TURRET_PITCH_MAX) pitch = TURRET_PITCH_MAX;
            if (pitch < TURRET_PITCH_MIN) pitch = TURRET_PITCH_MIN;
            best = (int)i;
            bestD = d;
            bestYaw = yaw;
            bestPitch = pitch;
            bestRaw = raw;
        }
        if (best < 0)
        {
            Slew(mod, w, 0.0f, 0.0f, dt, TURRET_YAW_SPEED * 0.5f, TURRET_PITCH_SPEED * 0.5f);
            continue;
        }
        float yaw = bestYaw, pitch = bestPitch;
        /* turn the short way round */
        while (yaw - w->yawNow > 3.14159265f) yaw -= 6.2831853f;
        while (yaw - w->yawNow < -3.14159265f) yaw += 6.2831853f;
        Slew(mod, w, yaw, pitch, dt, TURRET_YAW_SPEED, TURRET_PITCH_SPEED);
        int onTarget = fabsf(yaw - w->yawNow) < AIM_TOLERANCE && fabsf(pitch - w->pitchNow) < AIM_TOLERANCE;
        /* never through the ship: where the launcher points now must be clear too */
        if (!onTarget || w->pitchNow < ArcLimit(k, w->yawNow) || g_now < g_nextShot || !HAS(spawn_projectile)) continue;

        /* fired the way the launcher points; the guidance does the rest */
        float muzzle[3], cp = cosf(w->pitchNow), sp = sinf(w->pitchNow), cy = cosf(w->yawNow), sy = sinf(w->yawNow);
        float dir[3] = {-cp * sy, cp * cy, sp};
        MountPoint(w, TURRET_RACKS[g_pod % 2], muzzle);
        int r = FireGuided(mod, muzzle, dir, g_flyers[best].entity, k ? 1.0f : -1.0f);
        g_rockets++;
        if (g_rockets <= 3 || g_rockets % 25 == 0)
            g_hf->log(mod, "  rocket %u from turret %c at %s %.0f m away, turned %.0f, tilted %.0f degrees (%s; result %d)",
                g_rockets, k ? 'R' : 'L', FlyerName(g_flyers[best].resource), (double)bestD,
                (double)(w->yawNow * 57.29578f), (double)(w->pitchNow * 57.29578f),
                bestPitch > bestRaw + 0.02f ? "under the hull's edge: it curves down" : "straight at it",
                r);
        g_pod++;
        g_nextShot = g_now + AA_INTERVAL;
    }

#if CANNON_TEST
    /* The cannons are not fired yet: they sweep slowly, to show they turn and tilt. */
    float t = g_now - g_slotStart;
    for (int k = 0; k < 2; k++)
        Slew(mod, &g_cannons[k], 0.35f * sinf(0.5f * t + (float)k), 0.12f + 0.12f * sinf(0.7f * t), dt, 1.0f, 1.0f);
#endif
}

static void RunJump(HfMod* mod)
{
    float t = g_now - g_jumpStart;
    if (!g_shipDone && t >= SHIP_AT)
    {
        g_shipDone = 1;
        if (g_jumping == 1) SpawnShip(mod);
        else RemoveShip(mod);
    }

    float wobble[3];
    if (g_ship != 0 && g_variants[g_slot].wobble && ShipWobble(g_jumping, t, wobble)) ShipScale3(mod, wobble);
    else if (g_jumping == 1 && g_ship != 0 && t < SHIP_AT + SETTLE_SECONDS + 0.2f)
    {
        float whole[3] = {g_shipScale, g_shipScale, g_shipScale}; /* settled exactly */
        ShipScale3(mod, whole);
    }

    if (t >= JUMP_SECONDS)
    {
        RemoveEffects(mod);
        g_jumping = 0;
        return;
    }
    float scale = EffectScale(t);
    for (int i = 0; i < MAX_EFFECTS; i++) SetScale(mod, g_effects[i], scale);
}

static void StopAll(HfMod* mod, int inWorld)
{
    if (inWorld)
    {
        RemoveEffects(mod);
        RemoveShip(mod);
    }
    TurretsOff(mod);
    memset(g_effects, 0, sizeof g_effects);
    g_ship = 0;
    g_glow = 0;
    g_isFrigate = 0;
    g_jumping = 0;
    g_running = 0;
}

static void Tick(HfMod* mod, float dt, void* user)
{
    g_now += dt;
    if (!g_running) return;
    if (g_hf->game_state(mod) != HF_STATE_MISSION)
    {
        g_hf->log(mod, "left the mission: test stopped");
        StopAll(mod, 0);
        return;
    }

    if (g_jumping) RunJump(mod);
    HoldShip(mod);
    GuideRockets(mod, dt);
    RunTurrets(mod, dt);

    float t = g_now - g_slotStart;
    if (!g_outDone && t >= JUMP_OUT_AT && !g_jumping)
    {
        g_outDone = 1;
        StartJump(mod, 2);
    }
    if (g_outDone && !g_jumping && t >= SLOT_SECONDS)
    {
        RemoveShip(mod); /* in case the jump out had no ship to remove */
        if (++g_slot >= VARIANTS)
        {
            g_hf->log(mod, "test finished");
            StopAll(mod, 1);
            return;
        }
        g_slotStart = g_now;
        g_outDone = 0;
        g_hf->log(mod, "%s", g_variants[g_slot].label);
        StartJump(mod, 1);
    }
}

static void Called(HfMod* mod, const HfStratagemEvent* event, void* user)
{
    if (event->type != g_stratagem && event->type != HF_STRATAGEM_RESUPPLY) return;
    HfSession session = {0};
    g_hf->session(mod, &session);
    if (session.role != HF_SESSION_SOLO)
    {
        g_hf->log(mod, "run this test in a solo mission");
        return;
    }
    if (g_running) return;
    memcpy(g_hold, event->position, sizeof g_hold);
    g_hold[2] += HEIGHT;
    g_hf->log(mod, "test started by stratagem type %u, %.0f m above the beacon; %u flyers tracked", event->type,
        (double)HEIGHT, g_flyerCount);
    g_rockets = 0;
    g_guidedLogged = 0;
    g_lookupFailLogged = 0;
    for (int k = 0; k < 2; k++) memcpy(g_turrets[k].pitchAt, TURRET_AT[k], sizeof TURRET_AT[k]);
    g_nextStatus = 0;
    g_running = 1;
    g_slot = 0;
    g_slotStart = g_now;
    g_outDone = 0;
    g_hf->log(mod, "%s", g_variants[0].label);
    StartJump(mod, 1);
}

static void EntitiesReady(HfMod* mod, HfEvent event, void* user)
{
    HfFn_CanGetResource canGet = hf_fn_CanGetResource(mod);
    if (!g_hf->load_package(mod, PACKAGE_LIBERATOR))
        g_hf->log(mod, "the Liberator's package did not load: %s", g_hf->last_log(mod));
    const char* names[] = {BUBBLE, LENS, RING, BEAM, GLOW, FRIGATE};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
    {
        uint64_t hash = g_hf->resource_hash(names[i]);
        g_hf->log(mod, "%s: unit %016llx %s", names[i], (unsigned long long)hash,
            canGet == NULL ? "(cannot check)" : canGet(UNIT_TYPE, hash) ? "is loaded" : "is NOT loaded");
    }
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* hf, HfMod* mod)
{
    g_hf = hf;
    if (hf->version < 17 || !HAS(resource_hash))
    {
        hf->log(mod, "needs HellForge's mod SDK 17 or later (this HellForge has %u)", hf->version);
        return 1;
    }
    for (size_t v = 0; v < VARIANTS; v++)
        for (int i = 0; i < MAX_EFFECTS && g_variants[v].effects[i] != NULL; i++)
            g_variants[v].hashes[i] = hf->resource_hash(g_variants[v].effects[i]);

    HfStratagem stratagem = {sizeof stratagem};
    /* The base must be one players can pick: one bad base refuses every new stratagem of the session. */
    stratagem.base = HF_STRATAGEM_ORBITAL_SMOKE_STRIKE;
    stratagem.name = "sfs/warp_bubble_test/stratagem";
    stratagem.title = "Warp Bubble Test";
    stratagem.description = "Test only: shows the warp bubble jump above the beacon. Solo missions.";
    stratagem.code = "UUDLRDU";
    stratagem.cooldown = 30.0f;
    stratagem.uses = -1;
    g_stratagem = hf->add_stratagem(mod, &stratagem);
    if (g_stratagem == 0) return 1;

    hf->on(mod, HF_EVENT_ENTITIES_READY, EntitiesReady, NULL);
    if (hf_on_stratagem(mod, Called, NULL, 0) || hf_on_game_thread(mod, Tick, NULL)) return 1;
    if (hf_on_spawn(mod, Spawned, NULL, 0) || hf_on_kill(mod, Killed, NULL, 0) || hf_on_mission_start(mod, MissionStarted, NULL, 0))
        hf->log(mod, "could not listen for spawns and kills: the turrets will have no targets");
    return 0;
}
