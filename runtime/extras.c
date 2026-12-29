/* The extras (F8): every map in the game's folder, and creatures and items that no map holds, made by the game's own functions. */
#include "machine.h"
#include "fixes.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* UGameEngine::SetClientTravel, ULevel::SpawnActor and UObject::StaticLoadClass. */
enum { CLIENT_TRAVEL = 0x1030231F, SPAWN_ACTOR = 0x1030169A, LOAD_CLASS = 0x101017D0, TRAVEL_ABSOLUTE = 0, LOAD_NO_WARN = 2 };

#define STORY "story"
#define SIDE "side level"
#define LOOSE "no way there"
#define MULTI "multiplayer"
/* The folder also holds an empty map called JMPAmazing without an ending, which the game would find first. */
static const Extra levels[] = {
    { "JTutorial", "Tutorial", STORY, "Where a new game starts." },
    { "JVillage", "Village", STORY, "Carrotus, after the tutorial." },
    { "JCanyon", "Canyon", STORY, "Lava, after the village." },
    { "JCastle", "Castle", STORY, "After the canyon." },
    { "Jcastlebas", "Castle basement", STORY, "Behind the castle." },
    { "JMPForest", "Carrotus Forest", SIDE, "The village has an exit to it." },
    { "JRocket", "Rocket Passageway", SIDE, "The village has an exit to it." },
    { "JRocket2", "Rocket", SIDE, "After the Rocket Passageway." },
    { "JLow", "Lair of Wind", LOOSE, "Large; the patch calls it unfinished." },
    { "DeanVillage004", "Carrotus Royal Village", LOOSE, "Another village." },
    { "DeanDungeon07", "Dungeon", LOOSE, "Dark and unfinished." },
    { "tomslevel", "Tom's level", LOOSE, "A bunker of metal." },
    { "tomswamp", "Tom's swamp", LOOSE, "Giant mushrooms." },
    { "surf", "Surf", LOOSE, "A slope of snow and a board." },
    { "JBoardin", "Boarding", LOOSE, "Nearly the same slope." },
    { "JRocket2Alec", "Rocket, Alec's", LOOSE, "Another version of the rocket." },
    { "Q", "Q, the test map", LOOSE, "The patch's own, full of items." },
    { "Jazz3D", "Old title", LOOSE, "The title from before the patch." },
    { "JMPAmazing.unr", "Amazing", MULTI, "Made for several players." },
    { "JMPClover", "Clover", MULTI, "Made for several players." },
    { "JMPClover2", "Clover 2", MULTI, "Made for several players." },
    { "JMPForest2", "Forest 2", MULTI, "It has an exit to the Lair of Wind." },
    { "JMPForts", "Forts", MULTI, "Made for several players." },
    { "JMPJack", "Jack", MULTI, "Made for several players." },
    { "JMPSandbox", "Sandbox", MULTI, "Made for several players." },
    { "JMPSkyHigh", "Sky High", MULTI, "Made for several players." } };
static const Extra things[] = {
    { "LavaBlob", "Lava blob", "enemy", "Big, red and glowing." },
    { "GiantBasicBlob", "Giant blob", "enemy", "No model exists: you cannot see it." },
    { "BasicBlob", "Blob", "enemy", "No model exists: you cannot see it." },
    { "TinyBasicBlob", "Tiny blob", "enemy", "No model exists: you cannot see it." },
    { "JazzAirCell", "Air cell", "cell", "An unseen blast that throws things off." },
    { "JazzBubbleCell", "Bubble cell", "cell", "It fits no weapon: only to look at." },
    { "JazzLightningCell", "Lightning cell", "cell", "It fits no weapon: only to look at." },
    { "JazzMedievalCell", "Medieval cell", "cell", "Arrows, which you cannot see." },
    { "JazzPumpCell", "Pump cell", "cell", "Pumps an enemy up like a balloon." },
    { "JazzSoundCell", "Sound cell", "cell", "Waves of sound, which you cannot see." },
    { "JazzStoneCell", "Stone cell", "cell", "Turns enemies to stone." },
    { "MysteryCell", "Mystery cell", "cell", "Shoots as the stone cell does." },
    { "JazzWaterCell", "Water cell", "cell", "Water, which you cannot see." },
    { "JazzFireCell", "Fire cell", "cell", "Fire. The multiplayer maps have it." },
    { "JazzIceCell", "Ice cell", "cell", "Ice. The Lair of Wind has it too." },
    { "ElectroShiv", "Electro shiv", "weapon", "The weapon no level holds." },
    { "MissileLauncher", "Missile launcher", "weapon", "The Lair of Wind has it too." },
    { "PoisonCarrot", "Poison carrot", "item", "Takes health instead of giving it." },
    { "SnowBoard", "Snowboard", "vehicle", "Touch it to ride." },
    { "FlyingSnowBoard", "Flying snowboard", "vehicle", "Touch it to ride." },
    { "RocketBoard", "Rocket board", "vehicle", "Touch it to ride." } };
const Extra *const extras[EXTRA_LISTS] = { levels, things };
const int extras_count[EXTRA_LISTS] = { sizeof levels / sizeof *levels, sizeof things / sizeof *things };

static int g_list = -1, g_which;               /* what waits for the tick */
static const char *g_said;

const char *extras_said(void) { return g_said; }
void extras_forget(void) { g_said = NULL; }
void extras_choose(int list, int k) { g_list = list, g_which = k, g_said = NULL; }

static uint32_t wide(const char *a, const char *b)               /* both in one, as the game writes text */
{
    static uint32_t text;
    uint32_t n = 0;
    if (!text) text = hle_va(hle_heap_alloc(256, 1));
    for (; *a; a++) MEM16(text + 2 * n++) = (uint8_t)*a;
    for (; *b; b++) MEM16(text + 2 * n++) = (uint8_t)*b;
    MEM16(text + 2 * n) = 0;
    return text;
}

static uint32_t object_of(const char *class, const char *name)   /* any of that class; name NULL: whatever it is called */
{
    const uint32_t objects = MEM32(OBJECTS), count = MEM32(OBJECTS + 4);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t o = MEM32(objects + 4 * i);
        if (o && MEM32(o + OBJECT_CLASS) && object_is_a(o, class) && (!name || object_is_named(o, name))) return o;
    }
    return 0;
}

static const char *travel(uint32_t player, const Extra *to)
{
    const uint32_t engine = object_of("GameEngine", NULL);
    const uint32_t args[4] = { MEM32(player + class_field("PlayerPawn", "Player")), wide(to->name, ""), 0, TRAVEL_ABSOLUTE };       /* player, address, with items, how */
    if (!engine) return "The game is not ready.";
    call_method(engine, CLIENT_TRAVEL, 4, args);
    return NULL;
}

/* In front of the player, nearer or further and a little higher until it fits. */
static const char *make(uint32_t player, uint32_t level, const Extra *what)
{
    static const float away[] = { 150.0f, 220.0f, 300.0f, 100.0f }, up[] = { 15.0f, 60.0f, 120.0f };
    const uint32_t base = object_of("Class", "Actor"), at = player + class_field("Actor", "Location"), yaw = MEM32(player + class_field("Actor", "Rotation") + 4);
    const uint32_t load[6] = { base, 0, wide("CalyGame.", what->name), 0, LOAD_NO_WARN, 0 };       /* base, in, name, file, flags, sandbox */
    const uint32_t class = call_method(0, LOAD_CLASS, 6, load);
    const double turn = (yaw & 0xFFFFu) * 3.14159265358979 / 32768.0;
    if (!class) return "The game cannot load it.";
    for (size_t u = 0; u < sizeof up / sizeof *up; u++) for (size_t a = 0; a < sizeof away / sizeof *away; a++) {
        const float place[3] = { MEMF(at) + away[a] * (float)cos(turn), MEMF(at + 4) + away[a] * (float)sin(turn), MEMF(at + 8) + up[u] };
        uint32_t args[13] = { class, [8] = yaw + 0x8000u };      /* class, name, owner, instigator, place, rotation, template, even if it touches something, remote */
        memcpy(args + 4, place, sizeof place);
        const uint32_t made = call_method(level, SPAWN_ACTOR, 13, args);
        if (!made) continue;
        fprintf(stderr, "[extra] %s at %.0f, %.0f, %.0f\n", what->name, (double)place[0], (double)place[1], (double)place[2]);
        return NULL;
    }
    return "There is no room in front of Jazz.";
}

/* Between two ticks nothing walks the level's list of actors. The title and the game's empty first level hold no player to put things before. */
void extras_tick(uint32_t level)
{
    if (g_list < 0) return;
    const uint32_t player = player_now();
    if (!player || MEM32(player + class_field("Actor", "XLevel")) != level) return;
    const Extra *what = &extras[g_list][g_which];
    const char *name = level_name(MEM32(player + class_field("Actor", "Level")));
    fprintf(stderr, "[extra] %s, chosen in %s\n", what->name, name);
    g_said = g_list == EXTRA_LEVELS ? travel(player, what) : !object_is_a(player, "JazzPlayer") || !strncasecmp(name, "jj3splash", 9) || !strncasecmp(name, "jazz3d", 6) || !strcasecmp(name, "entry") ? "Start a level first." : make(player, level, what);
    g_list = -1;
    if (g_said) fprintf(stderr, "[extra] %s\n", g_said); else menu_close();
}
