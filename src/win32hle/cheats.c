#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
/*
 * In-game cheat menu: a small touch panel drawn over the picture, with
 * toggles that write the lifted Yuri's Revenge 1.001 game state directly
 * (offsets verified against YRpp and the lifted code).
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "win32hle.h"
#include "cheats.h"

HleCheatState g_cheats;

/* Record each missing aircraft type once per QA process. */
void hle_trace_aircraft_fallback(uint32_t type) {
#if defined(__APPLE__) && TARGET_OS_SIMULATOR
    static uint32_t seen[64];
    static unsigned used;
    if (type<0x400000u || type>=0x0FFFF000u || (type&3) || used>=64) return;
    for (unsigned i=0;i<used;i++) if (seen[i]==type) return;
    seen[used++]=type;
    if (getenv("RA2_RESULT_TRACE"))
        fprintf(stderr,"[aircraft-fallback] %.20s\n",(char*)hle_ptr(type+0x24));
#else
    (void)type;
#endif
}

/* Log the scenario the engine resolved, even when capacity validation
 * blocks launch before the first result sample. */
void hle_trace_skirmish_map(uint32_t capacity) {
#if defined(__APPLE__) && TARGET_OS_SIMULATOR
    if (!getenv("RA2_RESULT_TRACE")) return;
    uint32_t index=MEM32(0xA8B254), entries=MEM32(0xA8B8CC);
    if (index>=MEM32(0xA8B8D8) || index>=65536 || entries<0x400000u ||
        entries>=0x0FFC0000u || (entries&3)) return;
    uint32_t scenario=MEM32(entries+4*index);
    if (scenario<0x400000u || scenario>=0x0FFFF000u || (scenario&3)) return;
    fprintf(stderr,"[scenario] index=%u capacity=%u file=%.128s\n",
            index,capacity,(const char *)hle_ptr(scenario+0x58));
#else
    (void)capacity;
#endif
}

void hle_trace_spread_limit(uint32_t type, uint32_t radius) {
#if defined(__APPLE__) && TARGET_OS_SIMULATOR
    if (getenv("RA2_RESULT_TRACE") && type>=0x400000u && type<0x0FFFF000u && !(type&3))
        fprintf(stderr,"[spread-limit] %.24s radius=%d tick=%u\n",
                (char*)hle_ptr(type+0x24),(int32_t)radius,SDL_GetTicks());
#else
    (void)type;
    (void)radius;
#endif
}

/* Fixed guest addresses (YR 1.001) */
#define ADDR_PLAYER_HOUSE   0xA83D4Cu
#define ADDR_HOUSE_ARRAY    0xA80228u   /* DynamicVectorClass<HouseClass*> object */
#define ADDR_FACTORY_ARRAY  0xA83E30u
#define ADDR_SUPER_ARRAY    0xA83CB8u
#define ADDR_TECHNO_ARRAY   0xA8EC78u
#define ADDR_MAP_INSTANCE   0x87F7E8u

#define OFF_HOUSE_CREDITS       0x30C
#define OFF_HOUSE_POWER_OUT     0x53A4
#define OFF_HOUSE_POWER_DRAIN   0x53A8
#define OFF_HOUSE_DEFEATED      501
#define OFF_HOUSE_IS_WINNER     503
#define OFF_HOUSE_AIDIFFICULTY  0x184
#define OFF_HOUSE_MULT_FIREPOWER 0x188
#define OFF_HOUSE_MULT_GROUND   0x190
#define OFF_HOUSE_MULT_AIR      0x198
#define OFF_HOUSE_MULT_ARMOR    0x1A0
#define OFF_HOUSE_MULT_ROF      0x1A8
#define OFF_HOUSE_MULT_COST     0x1B0
#define OFF_HOUSE_MULT_BUILD    0x1B8
#define OFF_HOUSE_ISHUMAN       0x1EC
#define OFF_HOUSE_INPLAYERCTRL  0x1ED
#define OFF_HOUSE_PRODUCTION    0x1EE
#define OFF_HOUSE_AUTOCREATE    0x1EF
#define OFF_HOUSE_AITRIGGERS    0x1F2
#define OFF_HOUSE_AUTOBASE      0x1F3
#define FUNC_ASSIGN_HANDICAP    0x4F6EC0u

#define OFF_TECHNO_OWNER        0x21C
#define OFF_TECHNO_HEALTH       108
#define OFF_TECHNO_VETERANCY    336
#define OFF_TECHNO_IRON_TIMER   396

#define OFF_FACTORY_PRODUCTION  36
#define OFF_FACTORY_QUEUE       0x44
#define OFF_FACTORY_PENDING     0x50
#define OFF_FACTORY_OBJECT      88
#define OFF_FACTORY_OWNER       108

#define OFF_SUPER_OWNER         44
#define OFF_SUPER_IS_READY      111

#define VEC_ITEMS               4
#define VEC_COUNT               16

#define FUNC_MAP_REVEAL         0x577D90u

static int vec_count(uint32_t obj) {
    int n = (int)MEM32(obj + VEC_COUNT);
    if (n < 0 || n > 8192) return 0;
    return n;
}
static uint32_t vec_item(uint32_t obj, int i) {
    uint32_t items = MEM32(obj + VEC_ITEMS);
    if (!items) return 0;
    return MEM32(items + (uint32_t)i * 4u);
}

extern __attribute__((weak)) int host_is_in_battle(void);
extern int hle_is_dialog_active(void);
extern const char *hle_font_file(const char *face, int bold, int italic);

static int in_battle(void) {
    if (host_is_in_battle && !host_is_in_battle()) return 0;
    if (hle_is_dialog_active && hle_is_dialog_active()) return 0;
    return 1;
}

static uint32_t player_house(void) {
    if (!in_battle()) return 0;
    return MEM32(ADDR_PLAYER_HOUSE);
}

static void reveal_map(uint32_t house) {
    uint32_t map = MEM32(ADDR_MAP_INSTANCE);
    if (!map || !house) return;
    uint32_t arg = house;
    hle_call_guest_method(FUNC_MAP_REVEAL, map, 1, &arg);
}

static int any_toggle_active(void) {
    return g_cheats.infinite_money || g_cheats.infinite_power || g_cheats.instant_build ||
           g_cheats.instant_supers || g_cheats.reveal_map || g_cheats.god_mode ||
           g_cheats.one_hit_kill || g_cheats.elite_units || g_cheats.free_build ||
           g_cheats.enemy_no_power || g_cheats.enemy_broke || g_cheats.instant_win;
}

/* ---- AI takeover ---------------------------------------------------------
 * Flipping the house from human to AI lets the engine's own HouseClass::AI
 * run its production, base building and attack logic for the player's side.
 * Flags and handicap are saved/restored so turning it off gives control back. */
typedef struct {
    uint32_t house;
    int saved;
    int applied_level;
    unsigned char is_human, in_ctrl, production, autocr, aitrig, autobase;
    uint32_t difficulty;
    double firepower, ground, air, armor, rof, cost, build;
} AiTakeoverState;
static AiTakeoverState g_ai;

static void ai_save(uint32_t h) {
    g_ai.house = h;
    g_ai.is_human = MEM8(h + OFF_HOUSE_ISHUMAN);
    g_ai.in_ctrl = MEM8(h + OFF_HOUSE_INPLAYERCTRL);
    g_ai.production = MEM8(h + OFF_HOUSE_PRODUCTION);
    g_ai.autocr = MEM8(h + OFF_HOUSE_AUTOCREATE);
    g_ai.aitrig = MEM8(h + OFF_HOUSE_AITRIGGERS);
    g_ai.autobase = MEM8(h + OFF_HOUSE_AUTOBASE);
    g_ai.difficulty = MEM32(h + OFF_HOUSE_AIDIFFICULTY);
    g_ai.firepower = MEMD(h + OFF_HOUSE_MULT_FIREPOWER);
    g_ai.ground = MEMD(h + OFF_HOUSE_MULT_GROUND);
    g_ai.air = MEMD(h + OFF_HOUSE_MULT_AIR);
    g_ai.armor = MEMD(h + OFF_HOUSE_MULT_ARMOR);
    g_ai.rof = MEMD(h + OFF_HOUSE_MULT_ROF);
    g_ai.cost = MEMD(h + OFF_HOUSE_MULT_COST);
    g_ai.build = MEMD(h + OFF_HOUSE_MULT_BUILD);
    g_ai.saved = 1;
    g_ai.applied_level = -1;
}

int hle_local_build_rules(uint32_t h) {
    return h && g_cheats.ai_takeover && g_ai.saved && g_ai.house==h &&
           g_ai.is_human && MEM32(ADDR_PLAYER_HOUSE)==h;
}

static void ai_write_flags(uint32_t h) {
    MEM8(h + OFF_HOUSE_ISHUMAN) = 0;
    /* Leave local command ownership intact while HouseClass runs AI. */
    MEM8(h + OFF_HOUSE_INPLAYERCTRL) = g_ai.in_ctrl;
    MEM8(h + OFF_HOUSE_PRODUCTION) = g_cheats.ai_produce ? 1 : 0;
    MEM8(h + OFF_HOUSE_AUTOCREATE) = g_cheats.ai_produce ? 1 : 0;
    MEM8(h + OFF_HOUSE_AITRIGGERS) = g_cheats.ai_attack ? 1 : 0;
    MEM8(h + OFF_HOUSE_AUTOBASE) = g_cheats.ai_expand ? 1 : 0;
}

static void ai_apply_strength(uint32_t h, int level) {
    /* AssignHandicap wants the reverse order: 0 Hard, 1 Normal, 2 Easy. */
    uint32_t diff = level <= 0 ? 2u : level == 1 ? 1u : 0u;
    hle_call_guest_method(FUNC_ASSIGN_HANDICAP, h, 1, &diff);
    if (level >= 3) {
        MEMD(h + OFF_HOUSE_MULT_FIREPOWER) *= 2.0;
        MEMD(h + OFF_HOUSE_MULT_ARMOR) *= 2.0;
        /* 006FD0C5 multiplies the weapon's reload interval in frames.
           A 25% faster firing rate needs a shorter interval. */
        MEMD(h + OFF_HOUSE_MULT_ROF) /= 1.25;
        MEMD(h + OFF_HOUSE_MULT_COST) *= 0.35;
        MEMD(h + OFF_HOUSE_MULT_BUILD) *= 0.35;
    }
}

static void ai_restore(void) {
    if (!g_ai.saved) return;
    uint32_t h = g_ai.house;
    if (h && MEM32(ADDR_PLAYER_HOUSE) == h) {
        MEM32(h + OFF_HOUSE_AIDIFFICULTY) = g_ai.difficulty;
        MEMD(h + OFF_HOUSE_MULT_FIREPOWER) = g_ai.firepower;
        MEMD(h + OFF_HOUSE_MULT_GROUND) = g_ai.ground;
        MEMD(h + OFF_HOUSE_MULT_AIR) = g_ai.air;
        MEMD(h + OFF_HOUSE_MULT_ARMOR) = g_ai.armor;
        MEMD(h + OFF_HOUSE_MULT_ROF) = g_ai.rof;
        MEMD(h + OFF_HOUSE_MULT_COST) = g_ai.cost;
        MEMD(h + OFF_HOUSE_MULT_BUILD) = g_ai.build;
        MEM8(h + OFF_HOUSE_ISHUMAN) = g_ai.is_human;
        MEM8(h + OFF_HOUSE_INPLAYERCTRL) = g_ai.in_ctrl;
        MEM8(h + OFF_HOUSE_PRODUCTION) = g_ai.production;
        MEM8(h + OFF_HOUSE_AUTOCREATE) = g_ai.autocr;
        MEM8(h + OFF_HOUSE_AITRIGGERS) = g_ai.aitrig;
        MEM8(h + OFF_HOUSE_AUTOBASE) = g_ai.autobase;
    }
    g_ai.saved = 0;
    g_ai.house = 0;
    g_ai.applied_level = -1;
}

static void credit_bonus(uint32_t player, int amount) {
    if (!player || amount <= 0) return;
    uint32_t c = MEM32(player + OFF_HOUSE_CREDITS);
    if (c > 900000000u) c = 900000000u;
    c += (uint32_t)amount;
    if (c > 999999999u) c = 999999999u;
    MEM32(player + OFF_HOUSE_CREDITS) = c;
}

/* YR factory stage 54 is complete (0x004C9B49). Filter the pending
 * object by its constructor vtable, never change the queued type. */
static void rush_matching(uint32_t player, int focus) {
    static const uint32_t classes[] = {0, 0x007F5C70u, 0x007E22A4u, 0x007E3EBCu, 0x007EB058u};
    if (!player || (unsigned)focus >= sizeof classes / sizeof classes[0]) return;
    int n = vec_count(ADDR_FACTORY_ARRAY);
    for (int i = 0; i < n; i++) {
        uint32_t f = vec_item(ADDR_FACTORY_ARRAY, i);
        if (!f || MEM32(f + OFF_FACTORY_OWNER) != player) continue;
        uint32_t obj = MEM32(f + OFF_FACTORY_OBJECT);
        if (!obj) continue;
        if (focus && (obj < 0x400000u || obj >= 0x10000000u || (obj & 3u) ||
                      MEM32(obj) != classes[focus])) continue;
        /* Let the factory finish its own payment, dispatch and queue update.
         * Writing 54 directly bypasses the last tick at 004C9B49. */
        if (MEM32(f + OFF_FACTORY_PRODUCTION) < 53)
            MEM32(f + OFF_FACTORY_PRODUCTION) = 53;
    }
}

static void rush_player_production(uint32_t player) {
    rush_matching(player, 0);
}

static void ready_player_supers(uint32_t player) {
    int n = vec_count(ADDR_SUPER_ARRAY);
    for (int i = 0; i < n; i++) {
        uint32_t sc = vec_item(ADDR_SUPER_ARRAY, i);
        if (sc && MEM32(sc + OFF_SUPER_OWNER)==player && MEM8(sc+0x6D) &&
            !MEM8(sc+OFF_SUPER_IS_READY)) {
            uint32_t silent=0;
            hle_call_guest_method(0x006CC080u,sc,1,&silent);
        }
    }
}

/* Mirror the one-shot grant and sidebar insertion used by the crate
 * reward at 00482D20. Targets are selected by the player in-game. */
static int grant_specials(uint32_t player, int selection) {
    static const char *ids[]={"NukeSpecial","IronCurtainSpecial","LightningStormSpecial",
        "ChronoSphereSpecial","PsychicDominatorSpecial","GeneticConverterSpecial"};
    int granted=0;
    for (int i=0;player && i<vec_count(ADDR_SUPER_ARRAY);++i) {
        uint32_t sc=vec_item(ADDR_SUPER_ARRAY,i);
        if (!sc || MEM32(sc+OFF_SUPER_OWNER)!=player) continue;
        uint32_t type=MEM32(sc+0x28);
        if (type<0x400000 || type>=0xffff000 || (type&3)) continue;
        const char *id=(const char*)hle_ptr(type+0x24);
        if (getenv("RA2_ORDER_TRACE")) fprintf(stderr,"[special] %.24s index=%u\n",id,MEM32(type+0x98));
        for (unsigned k=0;k<sizeof ids/sizeof ids[0];k++) {
            if ((selection && k+1!=(unsigned)selection) || memcmp(id,ids[k],strlen(ids[k])+1)) continue;
            if (!MEM8(sc+0x6D)) {
                uint32_t args[]={1,0,0};
                hle_call_guest_method(0x006CB560u,sc,3,args);
                if (!MEM8(sc+0x6D)) break;
                uint32_t icon[]={0x1f,MEM32(type+0x98)};
                hle_call_guest_method(0x006A6300u,0x0087F7E8u,2,icon);
            }
            if (!MEM8(sc+OFF_SUPER_IS_READY)) {
                uint32_t silent=0;
                hle_call_guest_method(0x006CC080u,sc,1,&silent);
            }
            if (MEM8(sc+OFF_SUPER_IS_READY)) granted++;
            break;
        }
    }
    return granted;
}

/* YR HouseClass::IsAlliedWith 004F9A50. Ignore invalid house indices. */
static int non_allied_house(uint32_t player, uint32_t other) {
    if (!player || !other || player == other) return 0;
    /* Neutral oil derricks and civilian buildings belong to non-player
     * houses even when their alliance mask is empty. */
    uint32_t type = MEM32(other+0x34);
    if (type<0x400000u || type>=0x0FFFF000u || (type&3) || MEM32(type)!=0x007EAB58u)
        return 0;
    const char *name = (const char *)hle_ptr(type+0x24);
    if (!*name || !strncasecmp(name,"Neutral",8) || !strncasecmp(name,"Special",8) ||
        !strncasecmp(name,"Civilian",9)) return 0;
    uint32_t index = MEM32(other + 0x30);
    return index < 32 && index != MEM32(player + 0x30) &&
           !(MEM32(player + 0x5788) & (1u << index));
}

/* The first word is the starting frame, not the duration (006F2C49
 * and 004B4D70). Leave a longer native Iron Curtain effect intact. */
static void refresh_iron_timer(uint32_t obj, uint32_t frame) {
    uint32_t timer = obj + OFF_TECHNO_IRON_TIMER;
    uint32_t start = MEM32(timer), duration = MEM32(timer+8);
    uint32_t elapsed = start == UINT32_MAX ? 0 : frame-start;
    if (duration > elapsed && duration-elapsed >= 15) return;
    MEM32(timer) = frame;
    MEM32(timer+8) = 15;
}

/* HouseClass's own defeat damage routine iterates a changing unit list,
 * applies damage through ReceiveDamage and runs the engine's cleanup. */
static void damage_all_enemies(uint32_t player) {
    if (!player || !MEM32(0x8871E0u)) return;
    int n = vec_count(ADDR_HOUSE_ARRAY);
    for (int i=0; i<n; ++i) {
        uint32_t other = vec_item(ADDR_HOUSE_ARRAY,i);
        if (!non_allied_house(player, other)) continue;
        hle_call_guest_method(0x004FC6D0u,other,0,NULL);
        if (getenv("RA2_ORDER_TRACE")) fprintf(stderr,"[clear] processed house %d\n",i);
    }
}

/* Remember the opening MCV before deployment. A captured construction
 * yard later in the match must not change the player's original faction. */
static uint32_t faction_house;
static unsigned faction;
static int stock_yuri;
static void reset_armor_schedule(void);
static unsigned opening_power, opening_barracks, opening_miners, opening_factory;

/* Limit the startup boost to the initial production chain. A deployed
 * slave miner leaves the building list, so cap repeat orders explicitly. */
static void yuri_opening(uint32_t player) {
    if (!player || opening_factory >= 3) return;
    for (int i=0;i<vec_count(ADDR_FACTORY_ARRAY);++i) {
        uint32_t f=vec_item(ADDR_FACTORY_ARRAY,i);
        if (!f || MEM32(f+OFF_FACTORY_OWNER)!=player ||
            MEM32(f+OFF_FACTORY_PRODUCTION)>=45) continue;
        uint32_t obj=MEM32(f+OFF_FACTORY_OBJECT);
        if (obj<0x400000u || obj>=0x0ffff000u || (obj&3) ||
            MEM32(obj)!=0x007E3EBCu) continue;
        uint32_t t=MEM32(obj+0x520);
        if (t<0x400000u || t>=0x0ffff000u || (t&3)) continue;
        const char *id=(const char *)hle_ptr(t+0x24);
        /* Placement can fail or the first factory can fall before the
           first tank. Allow two native rebuild orders, keeping the rest
           of the opening closed once the first factory is ordered. */
        if (opening_factory && strcmp(id,"YAWEAP")) continue;
        if (!strcmp(id,"YAPOWR") && !opening_power) opening_power=1;
        else if (!strcmp(id,"YABRCK") && !opening_barracks) opening_barracks=1;
        else if (!strcmp(id,"YAREFN") && opening_miners<4) ++opening_miners;
        else if (!strcmp(id,"YAWEAP")) ++opening_factory;
        else continue;
        MEM32(f+OFF_FACTORY_PRODUCTION)=45;
        if (getenv("RA2_ORDER_TRACE")) fprintf(stderr,"[opening] %s stage=45\n",id);
        return;
    }
}
static void watch_mcv(uint32_t player) {
    if (player!=faction_house) { faction_house=player; faction=0; stock_yuri=0;
        reset_armor_schedule();
        opening_power=opening_barracks=opening_miners=opening_factory=0; }
    if (!player || faction) return;
    static const char *ids[]={"AMCV","SMCV","PCV","CMCV","CBMCV"};
    for (int i=0; i<vec_count(ADDR_TECHNO_ARRAY); ++i) {
        uint32_t obj = vec_item(ADDR_TECHNO_ARRAY,i);
        if (obj<0x400000u || obj>=0x0FFFF000u || (obj&3) || MEM32(obj)!=0x7F5C70u ||
            MEM32(obj+OFF_TECHNO_OWNER)!=player) continue;
        uint32_t type=MEM32(obj+0x6C4);
        if (type<0x400000u || type>=0x0FFFF000u || (type&3) || MEM32(type)!=0x7F6218u) continue;
        for (unsigned j=0;j<sizeof ids/sizeof ids[0];++j)
            if (!memcmp(hle_ptr(type+0x24),ids[j],strlen(ids[j])+1)) {
                if (j>=3) {
                    char mode[32];
                    hle_mode_read(mode,sizeof mode);
                    if (j==4) { if (strcmp(mode,"ZB49")) continue; faction=6; }
                    else if (!strcmp(mode,"GH")) faction=4;
                    else if (!strcmp(mode,"DDLYGH")) faction=5;
                    else continue;
                } else {
                    faction=j+1;
                    if (faction==3) {
                        char mode[32];
                        hle_mode_read(mode,sizeof mode);
                        stock_yuri=!strcmp(mode,"YR");
                    }
                }
                if (getenv("RA2_ORDER_TRACE")) fprintf(stderr,"[faction] %s\n",ids[j]);
                return;
            }
    }
}

/* Give Brutal a reserve, without reducing larger treasuries. Keep the
 * real drain intact so handing control back restores the power balance. */
static uint32_t reserve_house, reserve_output, reserve_written;

static uint32_t power_house, power_margin;

static uint32_t blackout_player, blackout_house[32], blackout_output[32];
static unsigned blackout_count;

static void suppress_output(uint32_t h) {
    if (!h || blackout_count >= 32) return;
    blackout_house[blackout_count] = h;
    blackout_output[blackout_count++] = MEM32(h + OFF_HOUSE_POWER_OUT);
    MEM32(h + OFF_HOUSE_POWER_OUT) = 0;
}

/* Restore only live houses from this match, before rechecking alliances. */
static void release_blackouts(uint32_t player) {
    if (blackout_count && player && player == blackout_player) {
        int n = vec_count(ADDR_HOUSE_ARRAY);
        for (int i=0; i<n; ++i) {
            uint32_t h = vec_item(ADDR_HOUSE_ARRAY,i);
            for (unsigned j=0; j<blackout_count; ++j)
                if (h == blackout_house[j] && !MEM32(h + OFF_HOUSE_POWER_OUT))
                    MEM32(h + OFF_HOUSE_POWER_OUT) = blackout_output[j];
        }
    }
    blackout_count = 0;
    blackout_player = player;
}

/* The engine replaces both totals before checking for a blackout.
 * Use the newly computed output as the value to restore on handoff. */
void hle_cheats_power_recomputed(uint32_t house) {
    for (unsigned j=0; j<blackout_count; ++j) {
        if (blackout_house[j] == house) {
            blackout_output[j] = MEM32(house + OFF_HOUSE_POWER_OUT);
            MEM32(house + OFF_HOUSE_POWER_OUT) = 0;
            return;
        }
    }
    if (!house || house != power_house || !power_margin) return;
    reserve_house = 0;
    int32_t drain = (int32_t)MEM32(house + OFF_HOUSE_POWER_DRAIN);
    if (drain < 0 || drain > INT32_MAX - 50000) return;
    uint32_t minimum = (uint32_t)drain + power_margin;
    uint32_t output = MEM32(house + OFF_HOUSE_POWER_OUT);
    if (output >= minimum) return;
    reserve_house = house;
    reserve_output = output;
    reserve_written = minimum;
    MEM32(house + OFF_HOUSE_POWER_OUT) = minimum;
}

static void update_reserves(uint32_t house, int brutal, int money, int power) {
    if (house && house == reserve_house &&
        MEM32(house + OFF_HOUSE_POWER_OUT) == reserve_written)
        MEM32(house + OFF_HOUSE_POWER_OUT) = reserve_output;
    reserve_house = 0;
    power_house = 0;
    if (!house) return;

    int32_t floor_cash = money ? 99999 : brutal ? 12000 : 0;
    if (floor_cash && (int32_t)MEM32(house + OFF_HOUSE_CREDITS) < floor_cash)
        MEM32(house + OFF_HOUSE_CREDITS) = (uint32_t)floor_cash;
    power_house = house;
    power_margin = power ? 50000u : brutal ? 500u : 0;
    hle_cheats_power_recomputed(house);
}

/* Free Build modifies HouseClass's Cost multiplier for as long as it is on.
 * Keep the original value so switching it off (or leaving the battle) does
 * not leave the player's economy permanently corrupted. */
static int g_freebuild_saved;
static uint32_t g_freebuild_house;
static double g_freebuild_cost;

static void free_build_apply(uint32_t player) {
    if (!player) return;
    if (!g_freebuild_saved || g_freebuild_house != player) {
        g_freebuild_house = player;
        g_freebuild_cost = MEMD(player + OFF_HOUSE_MULT_COST);
        g_freebuild_saved = 1;
    }
    MEMD(player + OFF_HOUSE_MULT_COST) = 0.0;
}

static void free_build_restore(void) {
    if (g_freebuild_saved && MEM32(ADDR_PLAYER_HOUSE) == g_freebuild_house)
        MEMD(g_freebuild_house + OFF_HOUSE_MULT_COST) = g_freebuild_cost;
    g_freebuild_saved = 0;
    g_freebuild_house = 0;
}

static void run_production_orders(uint32_t player);
static void reinforce_armor(uint32_t player);

/* Remove temporary multipliers before AI snapshots or difficulty changes.
 * Never carry a saved multiplier into a different battle. */
static uint32_t boost_house;
static double boost_base;
static void reset_overlays(uint32_t current) {
    if (current && current == boost_house)
        MEMD(current + OFF_HOUSE_MULT_FIREPOWER) = boost_base;
    boost_house = 0;
    if (g_freebuild_saved && current && current == g_freebuild_house)
        free_build_restore();
    else
        g_freebuild_saved = 0;
}

static void boost_firepower(uint32_t player) {
    boost_house = player;
    boost_base = MEMD(player + OFF_HOUSE_MULT_FIREPOWER);
    MEMD(player + OFF_HOUSE_MULT_FIREPOWER) = boost_base * 100.0;
}

static void reset_battle_panel(void);

void hle_cheats_tick(void) {
    static int ai_env_done;
    if (!ai_env_done) {
        ai_env_done = 1;
        g_cheats.ai_produce = 1;
        g_cheats.ai_expand = 1;
        g_cheats.ai_attack = 1;
        const char *v = getenv("RA2_CHEAT_AI");
        if (v && *v) {
            int lv = atoi(v);
            if (lv < 0) lv = 0;
            if (lv > 3) lv = 3;
            g_cheats.ai_takeover = 1;
            g_cheats.ai_level = lv;
            fprintf(stderr, "[cheat] AI takeover enabled from env, level %d\n", lv);
        }
    }
    int in_b = (!host_is_in_battle || host_is_in_battle());
    /* The tactical flag can stay set through score dialog 0x108.
     * Freeze per-frame writes while a dialog owns the screen. Keep the
     * AI snapshot intact for a pause menu that returns to play. */
    if (!in_b || hle_active_dialog_resource() == 0x108)
        reset_battle_panel();
    if (in_b && hle_is_dialog_active()) return;
    uint32_t battle_player = in_b ? MEM32(ADDR_PLAYER_HOUSE) : 0;
    reset_overlays(battle_player);
    watch_mcv(battle_player);
#if defined(__APPLE__) && TARGET_OS_SIMULATOR
    /* Observe the native result independently of AI orders. Living objects
     * can still include queued units and non-victory structures. */
    static uint32_t next_result;
    if (battle_player && (int32_t)(SDL_GetTicks()-next_result)>=0 &&
        getenv("RA2_RESULT_TRACE")) {
        if (!next_result) {
            for (int j=0;j<vec_count(0x887568u);++j) {
                uint32_t w=vec_item(0x887568u,j);
                if (w && !strcasecmp(hle_ptr(w+0x24),"NukePayload"))
                    fprintf(stderr,"[payload] index=%d projectile=%x warhead=%x\n",j,MEM32(w+0xA0),MEM32(w+0xAC));
            }
        }
        next_result = SDL_GetTicks()+2000;
        int n = vec_count(ADDR_HOUSE_ARRAY);
        if (n > 32) n = 32;
        uint32_t houses[32];
        int yards=0, plants=0, refineries=0, tech_labs=0, grinders=0;
        int structures[32]={0}, mobiles[32]={0};
        enum { remaining_limit = 24 };
        uint32_t last_units[32][remaining_limit];
        for (int i=0;i<n;++i) houses[i]=vec_item(ADDR_HOUSE_ARRAY,i);
        int count = vec_count(ADDR_TECHNO_ARRAY);
        for (int j=0;j<count;++j) {
            uint32_t obj=vec_item(ADDR_TECHNO_ARRAY,j);
            if (obj<0x400000u || obj>=0x0FFFF000u || (obj&3) ||
                (int32_t)MEM32(obj+OFF_TECHNO_HEALTH)<=0) continue;
            uint32_t vt=MEM32(obj), owner=MEM32(obj+OFF_TECHNO_OWNER);
            for (int i=0;i<n;++i) if (owner==houses[i]) {
                if (vt==0x007E3EBCu) {
                    int stage=-1;
                    for (int a=0;a<vec_count(ADDR_FACTORY_ARRAY);++a) {
                        uint32_t f=vec_item(ADDR_FACTORY_ARRAY,a);
                        if (f && MEM32(f+OFF_FACTORY_OBJECT)==obj) {
                            stage=(int)MEM32(f+OFF_FACTORY_PRODUCTION);
                            break;
                        }
                    }
                    if (stage<0) ++structures[i];
                    /* Count all completed Yuri facilities, even when the
                       short base listing below has reached its limit. */
                    if (stock_yuri && owner==battle_player && stage<0) {
                        uint32_t type=MEM32(obj+0x520);
                        if (type>=0x400000u && type<0x0FFFF000u && !(type&3)) {
                            const char *id=hle_ptr(type+0x24);
                            yards += !memcmp(id,"YACNST",7);
                            plants += !memcmp(id,"YAWEAP",7);
                            refineries += !memcmp(id,"YAREFN",7);
                            tech_labs += !memcmp(id,"YATECH",7);
                            grinders += !memcmp(id,"YAGRND",7);
                        }
                    }
                    if (owner==battle_player && (structures[i]<6 || (stock_yuri && stage>=0))) {
                        uint32_t type=MEM32(obj+0x520);
                        if (type>=0x400000u && type<0x0FFFF000u && !(type&3))
                            fprintf(stderr,"[base] %.20s stage=%d power=%u drain=%u\n",
                                (char*)hle_ptr(type+0x24),stage,MEM32(owner+OFF_HOUSE_POWER_OUT),
                                MEM32(owner+OFF_HOUSE_POWER_DRAIN));
                    }
                }
                else if (vt==0x007F5C70u || vt==0x007E22A4u || vt==0x007EB058u) {
#if defined(__APPLE__) && TARGET_OS_SIMULATOR
                    if (owner==battle_player && vt==0x007F5C70u) {
                        uint32_t t=MEM32(obj+0x6C4);
                        if (t>=0x400000u && t<0x0FFFF000u && !(t&3)) {
                            const char *id=hle_ptr(t+0x24);
                            if (!strncmp(id,"CBMCV",5)) {
                                uint32_t bits=MEM32(obj+OFF_TECHNO_VETERANCY);
                                float rank;
                                memcpy(&rank,&bits,sizeof rank);
                                fprintf(stderr,"[china-mcv] %.20s health=%d veterancy=%.4f obj=%x elite_toggle=%d\n",
                                        id,(int)MEM32(obj+OFF_TECHNO_HEALTH),rank,obj,
                                        (int)g_cheats.elite_units);
                            }
                        }
                    }
#endif
                    if (mobiles[i]<remaining_limit) last_units[i][mobiles[i]]=obj;
                    ++mobiles[i];
                }
                break;
            }
        }
        if (stock_yuri)
            fprintf(stderr,"[facilities] ms=%u yards=%d plants=%d refineries=%d labs=%d credits=%d power=%d drain=%d grinders=%d\n",
                    SDL_GetTicks(),yards,plants,refineries,tech_labs,
                    (int)MEM32(battle_player+OFF_HOUSE_CREDITS),
                    (int)MEM32(battle_player+OFF_HOUSE_POWER_OUT),
                    (int)MEM32(battle_player+OFF_HOUSE_POWER_DRAIN),grinders);
        for (int i=0;i<n;++i) {
            uint32_t h=houses[i];
            if (h<0x400000u || h>=0x0FFF0000u || (h&3)) continue;
            uint32_t type=MEM32(h+0x34);
            if (type<0x400000u || type>=0x0FFFF000u || (type&3)) continue;
            /* Distinguish remaining units from factory objects in small endgames. */
            if (!structures[i] && mobiles[i]>0 && mobiles[i]<=remaining_limit &&
                (h==battle_player || non_allied_house(battle_player,h)) && !MEM8(h+OFF_HOUSE_DEFEATED)) {
                fprintf(stderr,"[remaining] slot=%d",i);
                for (int k=0;k<mobiles[i];++k) {
                    uint32_t obj=last_units[i][k];
                    uint32_t t=MEM32(obj+(MEM32(obj)==0x7EB058u ? 0x6C0 : 0x6C4));
                    int queued=0;
                    for (int a=0;a<vec_count(ADDR_FACTORY_ARRAY);++a) {
                        uint32_t factory=vec_item(ADDR_FACTORY_ARRAY,a);
                        if (factory && MEM32(factory+OFF_FACTORY_OBJECT)==obj) {
                            queued=1;
                            break;
                        }
                    }
                    const char *id=t>=0x400000u && t<0x0FFFF000u && !(t&3) ?
                        (const char*)hle_ptr(t+0x24) : "?";
                    fprintf(stderr," %.20s%s",id,queued?"(queued)":"");
                    if (h==battle_player && MEM32(obj)==0x7F5C70u) {
                        fprintf(stderr,"@%x(hp=%d,m=%d,q=%d)",obj,
                            (int)MEM32(obj+OFF_TECHNO_HEALTH),
                            (int)MEM32(obj+0xAC),(int)MEM32(obj+0xB4));
                        /* Unit vtable +0x48 (005F65A0) copies this position.
                           Equal missions alone do not imply a stationary unit. */
                        fprintf(stderr,"[xyz=%d,%d,%d]",(int32_t)MEM32(obj+0x9C),
                            (int32_t)MEM32(obj+0xA0),(int32_t)MEM32(obj+0xA4));
                    }
                }
                fprintf(stderr,"\n");
            }
            fprintf(stderr,"[result] ms=%u slot=%d %.20s self=%d enemy=%d defeated=%u winner=%u buildings=%d mobiles=%d\n",
                next_result-2000,i,(char*)hle_ptr(type+0x24),h==battle_player,
                non_allied_house(battle_player,h),(unsigned)MEM8(h+OFF_HOUSE_DEFEATED),
                (unsigned)MEM8(h+OFF_HOUSE_IS_WINNER),structures[i],mobiles[i]);
        }
    }
    /* Isolated simulator benchmark. Use the same handicap, cash and
     * power floor as the level-3 player, only on opposing CPU houses. */
    static uint32_t rivals[32];
    if (!battle_player) memset(rivals,0,sizeof rivals);
    else if (getenv("RA2_QA_BRUTAL_RIVALS")) {
        int n=vec_count(ADDR_HOUSE_ARRAY);
        for (int i=0;i<n && i<32;++i) {
            uint32_t h=vec_item(ADDR_HOUSE_ARRAY,i);
            if (!non_allied_house(battle_player,h) || MEM8(h+OFF_HOUSE_ISHUMAN) ||
                MEM8(h+OFF_HOUSE_DEFEATED)) continue;
            if (rivals[i]!=h) {
                rivals[i]=h;
                ai_apply_strength(h,3);
                fprintf(stderr,"[brutal-rival] slot=%d difficulty=%d\n",i,(int)MEM32(h+OFF_HOUSE_AIDIFFICULTY));
            }
            if ((int32_t)MEM32(h+OFF_HOUSE_CREDITS)<12000) MEM32(h+OFF_HOUSE_CREDITS)=12000;
            uint32_t drain=MEM32(h+OFF_HOUSE_POWER_DRAIN);
            if (drain<1000000 && MEM32(h+OFF_HOUSE_POWER_OUT)<drain+500)
                MEM32(h+OFF_HOUSE_POWER_OUT)=drain+500;
        }
    }
    static uint32_t next_inventory;
    if (battle_player && (int32_t)(SDL_GetTicks()-next_inventory)>=0) {
        next_inventory = SDL_GetTicks()+5000;
        if (getenv("RA2_ORDER_TRACE")) {
            static int traced_houses;
            if (!traced_houses && vec_count(ADDR_HOUSE_ARRAY)>1) {
                traced_houses = 1;
                for (int i=0;i<vec_count(ADDR_HOUSE_ARRAY);++i) {
                    uint32_t h=vec_item(ADDR_HOUSE_ARRAY,i);
                    if (!h) continue;
                    uint32_t type=MEM32(h+0x34);
                    if (type>=0x400000u && type<0x0FFFF000u && !(type&3))
                        fprintf(stderr,"[house] %.20s vt=%x hostile=%d\n",
                            (char*)hle_ptr(type+0x24),MEM32(type),non_allied_house(battle_player,h));
                }
            }
            fprintf(stderr, "[inventory]");
            unsigned discs=0, unassigned=0, guarding=0, pending=0, hunting=0;
            int count = vec_count(ADDR_TECHNO_ARRAY);
            for (int i=0; i<count; ++i) {
                uint32_t obj = vec_item(ADDR_TECHNO_ARRAY,i);
                if (obj<0x400000u || obj>=0x0FFFF000u || (obj&3)) continue;
                uint32_t vt = MEM32(obj);
                if (vt!=0x7F5C70u && vt!=0x7E22A4u && vt!=0x7EB058u) continue;
                if (MEM32(obj+OFF_TECHNO_OWNER)!=battle_player ||
                    (int32_t)MEM32(obj+OFF_TECHNO_HEALTH)<=0) continue;
                uint32_t type = MEM32(obj+(vt==0x7EB058u ? 0x6C0 : 0x6C4));
                if (type<0x400000u || type>=0x0FFFF000u || (type&3) ||
                    MEM32(type)!=(vt==0x7EB058u?0x7EB610u:vt==0x7F5C70u?0x7F6218u:0x7E2868u)) continue;
                int queued = 0;
                for (int j=0; j<vec_count(ADDR_FACTORY_ARRAY); ++j) {
                    uint32_t f = vec_item(ADDR_FACTORY_ARRAY,j);
                    if (f && MEM32(f+OFF_FACTORY_OBJECT)==obj) { queued=1; break; }
                }
                if (!queued && vt==0x7F5C70u && !memcmp(hle_ptr(type+0x24),"DISK",5)) {
                    uint32_t mission=MEM32(obj+0xAC);
                    ++discs;
                    if (MEM32(obj+0xB4)!=UINT32_MAX) ++pending;
                    else if (mission==UINT32_MAX) ++unassigned;
                    else if (mission==5) ++guarding;
                    else if (mission==15) ++hunting;
                }
                fprintf(stderr," %.16s@%x%s",(char*)hle_ptr(type+0x24),obj,queued?"*":"");
            }
            fprintf(stderr,"\n");
            if (discs) fprintf(stderr,"[disc-state] total=%u unassigned=%u guard=%u pending=%u hunt=%u other=%u\n",
                discs,unassigned,guarding,pending,hunting,discs-unassigned-guarding-pending-hunting);
        }
    }
#endif
    if (g_cheats.ai_takeover) {
        if (battle_player) {
            if (!g_ai.saved || g_ai.house != battle_player) {
                if (g_ai.saved) { g_ai.saved = 0; g_ai.house = 0; g_ai.applied_level = -1; }
                ai_save(battle_player);
            }
            if (g_ai.applied_level != g_cheats.ai_level) {
                ai_apply_strength(battle_player, g_cheats.ai_level);
                g_ai.applied_level = g_cheats.ai_level;
            }
            ai_write_flags(battle_player);
        } else if (!in_b && (g_ai.saved || g_ai.house)) {
            g_ai.saved = 0;
            g_ai.house = 0;
            g_ai.applied_level = -1;
        }
    } else if (g_ai.saved) {
        ai_restore();
    }
    if (g_cheats.one_hit_kill && battle_player) boost_firepower(battle_player);

    release_blackouts(battle_player);
    update_reserves(battle_player, g_cheats.ai_takeover && g_cheats.ai_level == 3,
                    g_cheats.infinite_money, g_cheats.infinite_power);
    if (g_cheats.production_focus && battle_player && !g_cheats.instant_build)
        rush_matching(battle_player, g_cheats.production_focus);
    /* Stock Yuri repeatedly rebuilds slave miners before its first factory.
     * Advance only construction under Brutal expansion, leaving explicit
     * focus, manual takeover and the final factory tick intact. */
    if (stock_yuri && g_cheats.ai_takeover && g_cheats.ai_level==3 &&
        g_cheats.ai_expand && g_cheats.ai_produce &&
        !g_cheats.production_focus && !g_cheats.instant_build)
        yuri_opening(battle_player);
    run_production_orders(battle_player);
    reinforce_armor(battle_player);
    if (!any_toggle_active()) return;
    uint32_t player = player_house();
    if (!player) return;

    if (g_cheats.instant_build) {
        rush_player_production(player);
    }
    if (g_cheats.instant_supers) {
        ready_player_supers(player);
    }
    if (g_cheats.free_build) free_build_apply(player);
    if (g_cheats.enemy_no_power || g_cheats.enemy_broke) {
        int n = vec_count(ADDR_HOUSE_ARRAY);
        for (int i = 0; i < n; i++) {
            uint32_t h = vec_item(ADDR_HOUSE_ARRAY, i);
            if (!non_allied_house(player, h)) continue;
            if (g_cheats.enemy_no_power) suppress_output(h);
            if (g_cheats.enemy_broke) MEM32(h + OFF_HOUSE_CREDITS) = 0;
        }
    }
    if (g_cheats.god_mode || g_cheats.elite_units || g_cheats.instant_win) {
        int n = vec_count(ADDR_TECHNO_ARRAY);
        for (int i = 0; i < n; i++) {
            uint32_t t = vec_item(ADDR_TECHNO_ARRAY, i);
            if (!t) continue;
            uint32_t owner = MEM32(t + OFF_TECHNO_OWNER);
            if (owner == player) {
                if (g_cheats.god_mode && (int32_t)MEM32(t + OFF_TECHNO_HEALTH)>0)
                    refresh_iron_timer(t, MEM32(0xA8ED84u));
                if (g_cheats.elite_units) MEM32(t + OFF_TECHNO_VETERANCY) = 0x40000000u; /* float 2.0f: elite */
            } else if (g_cheats.instant_win && non_allied_house(player, owner)) {
                MEM32(t + OFF_TECHNO_HEALTH) = 0;
            }
        }
    }
    if (g_cheats.instant_win) {
        int n = vec_count(ADDR_HOUSE_ARRAY);
        for (int i = 0; i < n; i++) {
            uint32_t h = vec_item(ADDR_HOUSE_ARRAY, i);
            if (!non_allied_house(player, h)) continue;
            MEM8(h + OFF_HOUSE_DEFEATED) = 1;
        }
        MEM8(player + OFF_HOUSE_IS_WINNER) = 1;
        g_cheats.instant_win = 0;
    }
    if (g_cheats.reveal_map) {
        static int rev_tick;
        if (++rev_tick >= 30) { rev_tick = 0; reveal_map(player); }
    }
}

/* Match current rules by ID, not by stock array positions. The game's
 * Begin_Production performs factory and queue checks (event 0x004C7130). */
static const char *order_ids[] = {"HTNK","MTNK","APOC","SREF","ORCA","BEAG","ZEP","MCV","Engineer"};
static const char *yuri_ids[]={"LTNK","YTNK","TELE","MIND","CAOS","SMIN","DISK","PCV","YENGINEER"};
static const char *china_ids[][9]={
    {"CLTNK","BGGY","CHOWI","V32","SEEK","CHAR","PLA","CMCV","SENGINEER"},
    {"CHTNK","BGGY","HOWIZ","V32","SEEK","CHAR","PLA","CMCV","SENGINEER"},
    {"CBLTNK","CBEMPT","CBSMECH","CBMLRS","CBHOWI","CBMIN","CCPLA","CBMCV","CCENG"}
};
static const char *zb_zh[]={"两栖轻坦克","电磁脉冲坦克","微控机器人","两栖战车","榴弹坦克","两栖矿车","解放军","中国基地车 · 长按候补一辆"};
static const char *zb_en[]={"Light tank","EMP tank","Wolverine","Hover MLRS","Howitzer","Miner","PLA infantry","Chinese MCV"};
static const char *china_zh[]={"主战坦克","多功能步兵车","重型战车","导弹车","运输直升机","采矿车","解放军","中国基地车 · 长按候补一辆"};
static const char *china_en[]={"Tank","IFV","Heavy vehicle","Missile launcher","Transport helicopter","Miner","PLA infantry","Chinese MCV"};
static const char *order_name(unsigned i) {
    if (faction>=4 && faction<=6) return china_ids[faction-4][i];
    return faction==3 ? yuri_ids[i] : order_ids[i];
}
static const char *yuri_zh[]={"狂风坦克","盖特机炮坦克","磁电坦克","精神控制车","神经突击车","奴隶矿车","镭射幽浮","尤里基地车 · 长按候补一辆"};
static const char *yuri_en[]={"Lasher","Gattling Tank","Magnetron","Mastermind","Chaos Drone","Slave Miner","Floating Disc","Yuri MCV"};
static const char *order_zh[] = {"犀牛坦克","灰熊坦克","天启坦克","光棱坦克","入侵者战机","黑鹰战机","基洛夫飞艇","基地车 · 长按候补一辆"};
static const char *order_en[] = {"Rhino","Grizzly","Apocalypse","Prism","Harrier","Black Eagle","Kirov","MCV · hold to retry once ready"};

static int queue_order(uint32_t player, unsigned choice) {
    if (!player || choice >= sizeof order_ids / sizeof order_ids[0]) return 0;
    static const char *mcv[]={NULL,"AMCV","SMCV","PCV"};
    static const char *engineer[]={NULL,"ENGINEER","SENGINEER","YENGINEER"};
    int infantry=choice==8 || (faction>=4 && choice==6);
    const char *id = faction>=4 ? order_name(choice) : choice==7 ? mcv[faction] : choice==8 ? engineer[faction] : order_name(choice);
    if (!id) return 0;
    for (int air = 0; air < (infantry ? 1 : 2); ++air) {
        uint32_t types = infantry ? 0xA8E348u : air ? 0xA8B218u : 0xA83CE0u;
        uint32_t table = infantry ? 0x7EB610u : air ? 0x7E2868u : 0x7F6218u;
        int count = vec_count(types);
        for (int i = 0; i < count; ++i) {
            uint32_t t = vec_item(types, i);
            if (t < 0x400000u || t >= 0x0FFFF000u || (t & 3) || MEM32(t) != table) continue;
            if (memcmp(hle_ptr(t + 0x24), id, strlen(id) + 1)) continue;
            uint32_t kind = hle_call_guest_method(MEM32(table + 0x2C),t,0,NULL);
            if (!kind || kind > 40) return 0;
            uint32_t group = MEM8(0x48DD24u + kind - 1);
            if (group >= 5 || MEM32(0x48DD10u + 4*group) != (infantry ? 0x48DCFAu : air ? 0x48DD03u : 0x48DCE7u)) return 0;
            uint32_t args[] = {kind, (uint32_t)i, 0, 0};
            return hle_call_guest_method(0x004FA350u,player,4,args) == 0;
        }
    }
    return 0;
}

/* Store choice + 1 so zero always means disabled. Kirovs use the
 * vehicle factory. Do not replace a manual job or queue a backlog. */
static uint32_t repeat_house, repeat_due[3];
static unsigned repeat_choice[3];
static int order_lane(unsigned choice) { if (faction>=4) return choice==6 ? 2 : 0; return faction!=3 && (choice == 4 || choice == 5); }
static void clear_orders(void) {
    repeat_house = 0;
    repeat_choice[0] = repeat_choice[1] = repeat_choice[2] = 0;
}
static int factory_busy(uint32_t player,int lane) {
    int busy = 0;
    for (int i=0; i<vec_count(ADDR_FACTORY_ARRAY); ++i) {
        uint32_t f = vec_item(ADDR_FACTORY_ARRAY,i);
        if (!f || MEM32(f+OFF_FACTORY_OWNER)!=player) continue;
        uint32_t obj = MEM32(f+OFF_FACTORY_OBJECT);
        if (!obj) {
            /* 004CA5A0 takes a pending type from +44 after +58 clears.
             * Leave that handoff to the game before filling an idle lane. */
            if (!MEM32(f+OFF_FACTORY_PENDING)) continue;
            uint32_t queue=MEM32(f+OFF_FACTORY_QUEUE);
            if (queue<0x400000u || queue>=0x10000000u || (queue&3)) return 1;
            uint32_t type=MEM32(queue);
            if (type<0x400000u || type>=0x10000000u || (type&3)) return 1;
            if (MEM32(type)==(lane==2 ? 0x7EB610u : lane ? 0x7E2868u : 0x7F6218u))
                return 1;
            continue;
        }
        if (obj<0x400000u || obj>=0x10000000u || (obj&3) ||
            MEM32(obj)==(lane==2 ? 0x7EB058u : lane ? 0x7E22A4u : 0x7F5C70u)) { busy=1; break; }
    }
    return busy;
}
static void run_production_orders(uint32_t player) {
    if (!repeat_house) return;
    if (player != repeat_house) { clear_orders(); return; }
    uint32_t now = SDL_GetTicks();
    for (int lane=0; lane<3; ++lane) {
        if (!repeat_choice[lane] || (int32_t)(now-repeat_due[lane])<0) continue;
        repeat_due[lane] = now+1000;
        if (factory_busy(player,lane)) continue;
        unsigned choice = repeat_choice[lane]-1;
        repeat_due[lane] = now+5000;
        int accepted = queue_order(player,choice);
        /* A held MCV order waits for a free factory, then stops after
         * one acceptance so it cannot monopolise vehicle production. */
        if (accepted && choice==7) repeat_choice[lane]=0;
        if (getenv("RA2_ORDER_TRACE"))
            fprintf(stderr,"[repeat] %s accepted=%d\n",order_name(choice),accepted);
    }
}

static int yuri_has_building(uint32_t player,const char *id) {
    for (int i=0;i<vec_count(ADDR_TECHNO_ARRAY);++i) {
        uint32_t obj=vec_item(ADDR_TECHNO_ARRAY,i);
        if (obj<0x400000u || obj>=0x0FFFF000u || (obj&3) ||
            MEM32(obj)!=0x7E3EBCu || MEM32(obj+OFF_TECHNO_OWNER)!=player ||
            (int32_t)MEM32(obj+OFF_TECHNO_HEALTH)<=0) continue;
        uint32_t type=MEM32(obj+0x520);
        if (type<0x400000u || type>=0x0FFFF000u || (type&3) ||
            memcmp(hle_ptr(type+0x24),id,strlen(id)+1)) continue;
        int queued=0;
        for (int j=0;j<vec_count(ADDR_FACTORY_ARRAY);++j) {
            uint32_t f=vec_item(ADDR_FACTORY_ARRAY,j);
            if (f && MEM32(f+OFF_FACTORY_OBJECT)==obj) { queued=1; break; }
        }
        if (!queued) return 1;
    }
    return 0;
}

/* Stock PCV requires both facilities. Never duplicate a packed yard,
 * including a vehicle currently leaving the weapons factory. */
static int yuri_needs_pcv(uint32_t player) {
    if ((int32_t)MEM32(player+OFF_HOUSE_CREDITS)<3000 ||
        yuri_has_building(player,"YACNST") || !yuri_has_building(player,"YAWEAP") ||
        !yuri_has_building(player,"YAGRND")) return 0;
    for (int i=0; i<vec_count(ADDR_TECHNO_ARRAY); ++i) {
        uint32_t obj=vec_item(ADDR_TECHNO_ARRAY,i);
        if (obj<0x400000u || obj>=0x0FFFF000u || (obj&3) || MEM32(obj)!=0x7F5C70u ||
            MEM32(obj+OFF_TECHNO_OWNER)!=player || (int32_t)MEM32(obj+OFF_TECHNO_HEALTH)<=0) continue;
        uint32_t type=MEM32(obj+0x6C4);
        if (type>=0x400000u && type<0x0FFFF000u && !(type&3) &&
            MEM32(type)==0x7F6218u && !memcmp(hle_ptr(type+0x24),"PCV",4)) return 0;
    }
    return 1;
}

static int yuri_lab_ready(uint32_t player) {
    return (int32_t)MEM32(player+OFF_HOUSE_CREDITS)>=4000 && yuri_has_building(player,"YATECH");
}

/* When a plant falls, help the native rebuild without choosing a new
 * job or placing anything. Leave the last construction ticks to the game. */
static void recover_yuri_plant(uint32_t player) {
    if (!opening_factory || (int32_t)MEM32(player+OFF_HOUSE_CREDITS)<4000) return;
    for (int i=0;i<vec_count(ADDR_FACTORY_ARRAY);++i) {
        uint32_t f=vec_item(ADDR_FACTORY_ARRAY,i);
        if (!f || MEM32(f+OFF_FACTORY_OWNER)!=player ||
            MEM32(f+OFF_FACTORY_PRODUCTION)>=45) continue;
        uint32_t obj=MEM32(f+OFF_FACTORY_OBJECT);
        if (obj<0x400000u || obj>=0x0FFFF000u || (obj&3) || MEM32(obj)!=0x7E3EBCu) continue;
        uint32_t type=MEM32(obj+0x520);
        if (type<0x400000u || type>=0x0FFFF000u || (type&3)) continue;
        const char *id=hle_ptr(type+0x24);
        if (memcmp(id,"YAWEAP",7) && memcmp(id,"YAREFN",7)) continue;
        if (yuri_has_building(player,"YAWEAP") || !yuri_has_building(player,"YACNST")) return;
        MEM32(f+OFF_FACTORY_PRODUCTION)=45;
        if (getenv("RA2_ORDER_TRACE")) fprintf(stderr,"[rebuild] %.6s stage=45\n",id);
        return;
    }
}

/* UnitClass +1E8 = QueueMission, mission 15 = Hunt (00816CE8).
 * Only redirect guarding tanks. Leave movement, capture, harvesting and
 * any already queued player command alone. */
static int send_idle_tanks(uint32_t player) {
    static const char *ids[] = {"MTNK","HTNK","APOC","SREF","MGTK","LTNK","TTNK","TANKD","YTNK","DISK","MIND"};
    int sent = 0;
    if (!player || MEM32(0x7F5C70u+0x1E8)!=0x005B35E0u) return 0;
    for (int i=0; i<vec_count(ADDR_TECHNO_ARRAY); ++i) {
        uint32_t obj = vec_item(ADDR_TECHNO_ARRAY,i);
        if (obj<0x400000u || obj>=0x0FFFF000u || (obj&3) || MEM32(obj)!=0x7F5C70u ||
            MEM32(obj+OFF_TECHNO_OWNER)!=player || (int32_t)MEM32(obj+OFF_TECHNO_HEALTH)<=0 ||
            MEM32(obj+0xAC)!=5 || MEM32(obj+0xB4)!=UINT32_MAX) continue;
        uint32_t type = MEM32(obj+0x6C4);
        if (type<0x400000u || type>=0x0FFFF000u || (type&3) || MEM32(type)!=0x7F6218u) continue;
        for (unsigned j=0; j<sizeof ids/sizeof ids[0]; ++j) {
            /* Mods may reuse these IDs for different units. */
            if (!stock_yuri && (!strcmp(ids[j],"YTNK") || !strcmp(ids[j],"DISK") ||
                               !strcmp(ids[j],"MIND"))) continue;
            if (memcmp(hle_ptr(type+0x24),ids[j],strlen(ids[j])+1)) continue;
            uint32_t args[] = {15,1};
            hle_call_guest_method(0x005B35E0u,obj,2,args);
            if (MEM32(obj+0xAC)==15 || MEM32(obj+0xB4)==15) ++sent;
            if (getenv("RA2_ORDER_TRACE"))
                fprintf(stderr,"[hunt] %s@%x mission=%d queued=%d\n",ids[j],obj,
                        (int)MEM32(obj+0xAC),(int)MEM32(obj+0xB4));
            break;
        }
    }
    return sent;
}

/* Slave miners and advanced vehicles share the tank lane. Advance the
 * job only, without canceling or replacing orders or forcing placement. */
static void advance_yuri_vehicle(uint32_t player) {
    for (int i=0;i<vec_count(ADDR_FACTORY_ARRAY);++i) {
        uint32_t f=vec_item(ADDR_FACTORY_ARRAY,i);
        if (!f || MEM32(f+OFF_FACTORY_OWNER)!=player ||
            MEM32(f+OFF_FACTORY_PRODUCTION)>=45) continue;
        uint32_t obj=MEM32(f+OFF_FACTORY_OBJECT);
        if (obj<0x400000u || obj>=0x0ffff000u || (obj&3) ||
            MEM32(obj)!=0x7F5C70u) continue;
        uint32_t type=MEM32(obj+0x6C4);
        if (type<0x400000u || type>=0x0ffff000u || (type&3) ||
            MEM32(type)!=0x7F6218u) continue;
        const char *id=hle_ptr(type+0x24);
        unsigned stage=0;
        if (!memcmp(id,"SMIN",5)) stage=45;
        else if (!memcmp(id,"DISK",5) || !memcmp(id,"MIND",5) || !memcmp(id,"TELE",5))
            stage=30;
        if (MEM32(f+OFF_FACTORY_PRODUCTION)>=stage) continue;
        MEM32(f+OFF_FACTORY_PRODUCTION)=stage;
        if (getenv("RA2_ORDER_TRACE"))
            fprintf(stderr,"[vehicle] %.4s tick=%u stage=%u\n",id,SDL_GetTicks(),stage);
        return;
    }
}

/* Use idle factory time between native AI teams. Explicit orders win. */
static uint32_t armor_last_order, armor_interval;
static unsigned yuri_next;
static void reset_armor_schedule(void) {
    armor_last_order = armor_interval = yuri_next = 0;
}
void hle_cheats_manual_production(void) {
    if (!g_cheats.ai_takeover || g_cheats.ai_level != 3) return;
    armor_last_order = SDL_GetTicks();
    armor_interval = 8000;
    if (getenv("RA2_ORDER_TRACE"))
        fprintf(stderr,"[armor-pause] tick=%u duration=8000\n",armor_last_order);
}

static void reinforce_armor(uint32_t player) {
    if (!player || !g_cheats.ai_takeover || g_cheats.ai_level!=3 ||
        !g_cheats.ai_produce || !g_cheats.ai_attack ||
        (faction!=1 && faction!=2 && !stock_yuri) || repeat_choice[0] ||
        g_cheats.production_focus>1) return;
    uint32_t now=SDL_GetTicks();
    if ((uint32_t)(now-armor_last_order) < armor_interval) return;
    int recheck_native = stock_yuri && armor_interval==1000;
    armor_last_order=now;
    armor_interval=5000;
    if (stock_yuri && g_cheats.ai_expand && !g_cheats.production_focus && !g_cheats.instant_build)
        recover_yuri_plant(player);
    if (factory_busy(player,0)) {
        /* A slave miner can tie up the lane for several seconds. Check
           for a free slot sooner, without replacing the native order. */
        if (stock_yuri) {
            armor_interval=1000;
            if (!g_cheats.production_focus && !g_cheats.instant_build)
                advance_yuri_vehicle(player);
        }
        return;
    }
    /* A native team can submit another vehicle just after the previous
       job leaves the lane. Confirm the gap before an automatic order. */
    if (recheck_native && !g_cheats.production_focus) {
        armor_interval=500;
        if (getenv("RA2_ORDER_TRACE")) fprintf(stderr,"[armor-recheck] tick=%u\n",now);
        return;
    }
    if (stock_yuri && g_cheats.ai_expand && !g_cheats.production_focus &&
        yuri_needs_pcv(player) && queue_order(player,7)) {
        if (!g_cheats.instant_build) rush_matching(player,1);
        if (getenv("RA2_ORDER_TRACE")) fprintf(stderr,"[rebuild] PCV accepted tick=%u\n",now);
        return;
    }
    /* Fill idle YR factories with a mix of anti-air and frontline tanks. */
    unsigned choice=stock_yuri ? (yuri_next & 1u) : (faction==2 ? 0 : 1);
    if (stock_yuri && !g_cheats.production_focus && yuri_next%4==3 && yuri_lab_ready(player))
        choice=yuri_next==7 ? 3 : 6; /* Mastermind or Floating Disk */

    int ok=queue_order(player,choice);
    if (!ok && stock_yuri && choice>1 && !factory_busy(player,0)) {
        choice=yuri_next & 1u;
        ok=queue_order(player,choice);
    }
    if (stock_yuri && ok) {
        yuri_next=(yuri_next+1)%12;
        armor_interval=3000;
        /* Only advance the tank just ordered in this previously idle lane. */
        if (!g_cheats.production_focus && !g_cheats.instant_build)
            rush_matching(player,1);
    }
    if (getenv("RA2_ORDER_TRACE"))
        fprintf(stderr,"[armor] %s accepted=%d tick=%u\n",order_name(choice),ok,now);
}

/* ---------------------------------------------------------------- touch UI */

enum {
    CHEAT_ROW_MONEY = 0,
    CHEAT_ROW_POWER,
    CHEAT_ROW_BUILD,
    CHEAT_ROW_SUPER,
    CHEAT_ROW_REVEAL,
    CHEAT_ROW_GOD,
    CHEAT_ROW_KILL,
    CHEAT_ROW_ELITE,
    CHEAT_ROW_AI,
    CHEAT_ROW_AI_LEVEL,
    CHEAT_ROW_AI_PRODUCE,
    CHEAT_ROW_AI_EXPAND,
    CHEAT_ROW_AI_ATTACK,
    CHEAT_ROW_FREE_BUILD,
    CHEAT_ROW_ENEMY_NO_POWER,
    CHEAT_ROW_ENEMY_BROKE,
    CHEAT_ROW_ADD_10K,
    CHEAT_ROW_ADD_100K,
    CHEAT_ROW_RUSH,
    CHEAT_ROW_READY_SUPERS,
    CHEAT_ROW_NUKE,
    CHEAT_ROW_WIN,
    CHEAT_ROW_CHEATS_OFF,
    CHEAT_ROW_FOCUS,
    CHEAT_ROW_ORDER,
    CHEAT_ROW_SPECIAL = CHEAT_ROW_ORDER + 8,
    CHEAT_ROW_COUNT = CHEAT_ROW_SPECIAL + 7
};

#define CHEAT_PAGE_ROWS 8
#define CHEAT_PAGE_COUNT ((CHEAT_ROW_COUNT + CHEAT_PAGE_ROWS - 1) / CHEAT_PAGE_ROWS)
#define CHEAT_HEADER_H 48
#define CHEAT_FOOTER_H 40
#define CHEAT_ROW_H 44
#define CHEAT_PRESS_PAGE 100

static const char *ai_level_zh(int lv) {
    switch (lv) {
    case 0: return "简单";
    case 1: return "普通";
    case 2: return "困难";
    default: return "变态";
    }
}
static const char *ai_level_en(int lv) {
    switch (lv) {
    case 0: return "Easy";
    case 1: return "Normal";
    case 2: return "Hard";
    default: return "Brutal";
    }
}

static int g_panel_open = 0;
static int hunt_sent;
static uint32_t hunt_until;
static uint32_t row_down, special_until;
static int special_count;
static int g_pressed = -2;   /* -2 none, -1 main button, >=0 row */
static int g_page = 0;
static int order_result, order_page, order_missing_plant;
static uint32_t order_until;
static SDL_Rect g_hit;
static int g_confirm = -1;
static uint32_t g_confirm_until;
/* Keep preferences, but do not reopen a menu or confirm an action
 * carried over from the previous battle. */
static void reset_battle_panel(void) {
    g_panel_open = 0;
    g_pressed = -2;
    g_confirm = -1;
    g_confirm_until = special_until = order_until = hunt_until = row_down = 0;
    g_page = 0;
}

static int pending_action(int item) {
    return g_confirm == item && (int32_t)(g_confirm_until - SDL_GetTicks()) > 0;
}

static int ui_scale(int w, int h) {
    int s = (w >= 1000 && h >= 1000) ? 2 : 1;
    int need_h = (CHEAT_PAGE_ROWS * CHEAT_ROW_H + CHEAT_HEADER_H + CHEAT_FOOTER_H) * s;
    if (need_h > h - 24 || 420 * s > w - 24) s = 1;
    return s;
}
static void button_rect(int w, int h, SDL_Rect *r) {
    int s = ui_scale(w, h);
    (void)h;
    /* small translucent corner handle instead of a big labelled box */
    r->x = 8 * s; r->y = 8 * s; r->w = 40 * s; r->h = 28 * s;
}
static void panel_rect(int w, int h, SDL_Rect *r) {
    int s = ui_scale(w, h);
    r->w = 420 * s;
    r->h = (CHEAT_PAGE_ROWS * CHEAT_ROW_H + CHEAT_HEADER_H + CHEAT_FOOTER_H) * s;
    r->x = (w - r->w) / 2;
    r->y = (h - r->h) / 2;
}

int hle_cheats_touch_down(int x, int y, int w, int h) {
    if (!in_battle()) return 0;
    if (!g_panel_open) {
        SDL_Rect b;
        button_rect(w, h, &b);
        if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) {
            g_hit = b;
            g_pressed = -1;
            return 1;
        }
        return 0;
    }
    SDL_Rect p;
    int s = ui_scale(w, h);
    panel_rect(w, h, &p);
    if (x < p.x || x >= p.x + p.w || y < p.y || y >= p.y + p.h) {
        g_confirm = -1;
        g_panel_open = 0;
        g_pressed = -2;
        return 1;
    }
    g_pressed = -2;
    int top = p.y + CHEAT_HEADER_H * s;
    int bottom = top + CHEAT_PAGE_ROWS * CHEAT_ROW_H * s;
    if (y >= bottom) {
        int tab = (x - p.x) * CHEAT_PAGE_COUNT / p.w;
        g_hit = (SDL_Rect){p.x + tab*p.w/CHEAT_PAGE_COUNT, bottom, p.w/CHEAT_PAGE_COUNT, CHEAT_FOOTER_H*s};
        g_pressed = CHEAT_PRESS_PAGE + tab;
        return 1;
    }
    if (y < top) return 1;
    row_down = SDL_GetTicks();
    int row = (y - top) / (CHEAT_ROW_H * s);
    g_hit = (SDL_Rect){p.x, top + row * CHEAT_ROW_H * s, p.w, CHEAT_ROW_H * s};
    if (row >= 0 && row < CHEAT_PAGE_ROWS &&
        g_page * CHEAT_PAGE_ROWS + row < CHEAT_ROW_COUNT)
        g_pressed = row;
    return 1;
}

void hle_cheats_touch_move(int x, int y) {
    SDL_Point point = {x,y};
    if (!SDL_PointInRect(&point, &g_hit)) g_pressed = -2;
}

void hle_cheats_touch_up(int x, int y) {
    hle_cheats_touch_move(x,y);
    int pressed = g_pressed;
    g_pressed = -2;
    if (pressed == -1) {
        g_panel_open = !g_panel_open;
        return;
    }
    if (!g_panel_open || pressed < 0) return;
    if (pressed >= CHEAT_PRESS_PAGE) {
        g_confirm = -1;
        g_page = pressed - CHEAT_PRESS_PAGE;
        return;
    }
    if (pressed >= CHEAT_PAGE_ROWS) return;
    int row = g_page * CHEAT_PAGE_ROWS + pressed;
    uint32_t player = player_house();
    if (row >= CHEAT_ROW_COUNT) return;
    if (row == CHEAT_ROW_AI_PRODUCE && SDL_GetTicks()-row_down >= 600) {
        order_page = g_page;
        order_result = queue_order(player,8);
        if (getenv("RA2_ORDER_TRACE")) fprintf(stderr,"[engineer] accepted=%d\n",order_result);
        order_until = SDL_GetTicks()+2000;
        hunt_until = 0;
        return;
    }
    if (row == CHEAT_ROW_AI_ATTACK && SDL_GetTicks()-row_down >= 600) {
        hunt_sent = send_idle_tanks(player);
        hunt_until = SDL_GetTicks()+3000;
        return;
    }
    if (row >= CHEAT_ROW_SPECIAL) {
        g_confirm = -1;
        special_count = grant_specials(player, (row - CHEAT_ROW_SPECIAL + 1) % 7);
        special_until = SDL_GetTicks() + 2800;
        return;
    }
    if (row >= CHEAT_ROW_ORDER) {
        if (player && SDL_GetTicks()-row_down >= 600) {
            unsigned choice = row-CHEAT_ROW_ORDER;
            int lane = order_lane(choice);
            if (repeat_house != player) clear_orders();
            repeat_house = player;
            repeat_choice[lane] = repeat_choice[lane]==choice+1 ? 0 : choice+1;
            repeat_due[lane] = SDL_GetTicks();
            order_until = 0;
            return;
        }
        order_page = g_page;
        order_result = queue_order(player, row - CHEAT_ROW_ORDER);
        order_missing_plant = !order_result && player && stock_yuri &&
                              !yuri_has_building(player,"YAWEAP");
        if (getenv("RA2_ORDER_TRACE")) fprintf(stderr, "[order] %s accepted=%d\n",
            order_name(row - CHEAT_ROW_ORDER), order_result);
        order_until = SDL_GetTicks() + 2000;
        return;
    }
    if (row==CHEAT_ROW_NUKE && SDL_GetTicks()-row_down>=600) {
        g_confirm=-1;
        special_count=grant_specials(player,1);
        special_until=SDL_GetTicks()+2800;
        return;
    }
    if ((row == CHEAT_ROW_NUKE || row == CHEAT_ROW_WIN) && !pending_action(row)) {
        g_confirm = row;
        g_confirm_until = SDL_GetTicks() + 3000;
        return;
    }
    g_confirm = -1;
    switch (row) {
    case CHEAT_ROW_MONEY:  g_cheats.infinite_money = !g_cheats.infinite_money; break;
    case CHEAT_ROW_POWER:  g_cheats.infinite_power = !g_cheats.infinite_power; break;
    case CHEAT_ROW_BUILD:  g_cheats.instant_build = !g_cheats.instant_build; break;
    case CHEAT_ROW_SUPER:  g_cheats.instant_supers = !g_cheats.instant_supers; break;
    case CHEAT_ROW_REVEAL: g_cheats.reveal_map = !g_cheats.reveal_map;
                           if (g_cheats.reveal_map) reveal_map(player); break;
    case CHEAT_ROW_GOD:    g_cheats.god_mode = !g_cheats.god_mode; break;
    case CHEAT_ROW_KILL:   g_cheats.one_hit_kill = !g_cheats.one_hit_kill; break;
    case CHEAT_ROW_ELITE:  g_cheats.elite_units = !g_cheats.elite_units; break;
    case CHEAT_ROW_AI:     g_cheats.ai_takeover = !g_cheats.ai_takeover; break;
    case CHEAT_ROW_AI_LEVEL: g_cheats.ai_level = (g_cheats.ai_level + 1) & 3; break;
    case CHEAT_ROW_AI_PRODUCE: g_cheats.ai_produce = !g_cheats.ai_produce; break;
    case CHEAT_ROW_AI_EXPAND:  g_cheats.ai_expand = !g_cheats.ai_expand; break;
    case CHEAT_ROW_AI_ATTACK:  g_cheats.ai_attack = !g_cheats.ai_attack; break;
    case CHEAT_ROW_FREE_BUILD: g_cheats.free_build = !g_cheats.free_build; break;
    case CHEAT_ROW_ENEMY_NO_POWER: g_cheats.enemy_no_power = !g_cheats.enemy_no_power; break;
    case CHEAT_ROW_ENEMY_BROKE: g_cheats.enemy_broke = !g_cheats.enemy_broke; break;
    case CHEAT_ROW_ADD_10K:  credit_bonus(player, 10000); break;
    case CHEAT_ROW_ADD_100K: credit_bonus(player, 100000); break;
    case CHEAT_ROW_RUSH:
        if (SDL_GetTicks()-row_down>=600) clear_orders();
        else if (player) rush_player_production(player);
        break;
    case CHEAT_ROW_READY_SUPERS:
        if (player && SDL_GetTicks()-row_down>=600) {
            special_count=grant_specials(player,0);
            special_until=SDL_GetTicks()+2800;
        } else if (player) ready_player_supers(player);
        break;
    case CHEAT_ROW_NUKE:     if (player) damage_all_enemies(player); break;
    case CHEAT_ROW_WIN:      g_cheats.instant_win = 1; break;
    case CHEAT_ROW_FOCUS:
        g_cheats.production_focus = (g_cheats.production_focus + 1) % 5;
        break;
    case CHEAT_ROW_CHEATS_OFF:
        clear_orders();
        memset(&g_cheats, 0, sizeof g_cheats);
        g_cheats.ai_produce = g_cheats.ai_expand = g_cheats.ai_attack = 1;
        g_confirm = -1;
        g_panel_open = 0;
        g_page = 0;
        break;
    }
}

/* ---------------------------------------------------------------- drawing */

static TTF_Font *g_font;
static int g_font_size;
static int g_cjk;

static const char *font_candidates[] = {
    "/System/Library/Fonts/PingFang.ttc",
    "/System/Library/Fonts/LanguageSupport/PingFang.ttc",
    "/System/Library/Fonts/Core/PingFang.ttc",
    "/System/Library/Fonts/Hiragino Sans GB.ttc",
    "/System/Library/Fonts/STHeiti Medium.ttc",
    "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
    "/System/Library/Fonts/Supplemental/Songti.ttc",
    NULL
};

static void ensure_font(int size) {
    if (g_font && g_font_size == size) return;
    if (!TTF_WasInit() && TTF_Init() != 0) return;
    if (g_font) { TTF_CloseFont(g_font); g_font = NULL; }
    g_font_size = size;
    g_cjk = 0;
    for (int i = 0; font_candidates[i]; i++) {
        if (access(font_candidates[i], R_OK) == 0) {
            g_font = TTF_OpenFont(font_candidates[i], size);
            if (g_font) { g_cjk = 1; return; }
        }
    }
    const char *p = hle_font_file("MS Sans Serif", 0, 0);
    if (p) g_font = TTF_OpenFont(p, size);
}

static void draw_text(SDL_Renderer *ren, const char *text, int x, int y, SDL_Color c) {
    if (!g_font || !text) return;
    SDL_Surface *s = TTF_RenderUTF8_Blended(g_font, text, c);
    if (!s) return;
    SDL_Texture *t = SDL_CreateTextureFromSurface(ren, s);
    if (t) {
        SDL_Rect r = { x, y, s->w, s->h };
        SDL_RenderCopy(ren, t, NULL, &r);
        SDL_DestroyTexture(t);
    }
    SDL_FreeSurface(s);
}

static const char *row_label_zh(int row) {
    switch (row) {
    case CHEAT_ROW_MONEY: return "无限金钱";
    case CHEAT_ROW_POWER: return "无限电力";
    case CHEAT_ROW_BUILD: return "快速完工 · 含步兵";
    case CHEAT_ROW_SUPER: return "已有超武快速充能";
    case CHEAT_ROW_REVEAL: return "全图视野";
    case CHEAT_ROW_GOD: return "全军无敌 · 铁幕保护";
    case CHEAT_ROW_KILL: return "己方火力 ×100";
    case CHEAT_ROW_ELITE: return "单位三星";
    case CHEAT_ROW_AI: return "AI 接管";
    case CHEAT_ROW_AI_PRODUCE: return "自动造兵 · 长按造工程师";
    case CHEAT_ROW_AI_EXPAND: return "AI自动扩建";
    case CHEAT_ROW_AI_ATTACK: return stock_yuri ? "自动进攻 · 长按派空闲坦克和飞碟" : "自动进攻 · 长按派空闲坦克";
    case CHEAT_ROW_FREE_BUILD: return "免费建造";
    case CHEAT_ROW_ENEMY_NO_POWER: return "敌方停电";
    case CHEAT_ROW_ENEMY_BROKE: return "抽空敌方资金";
    case CHEAT_ROW_ADD_10K: return "+10,000 金钱";
    case CHEAT_ROW_ADD_100K: return "+100,000 金钱";
    case CHEAT_ROW_RUSH: return "加速生产 · 长按停连产";
    case CHEAT_ROW_READY_SUPERS: return "超武就绪 · 长按领核弹等";
    case CHEAT_ROW_NUKE: return "消灭敌军 · 长按只领核弹";
    case CHEAT_ROW_WIN: return "立即获胜";
    case CHEAT_ROW_CHEATS_OFF: return "关闭全部作弊";
    }
    return "";
}
static const char *row_label_en(int row) {
    switch (row) {
    case CHEAT_ROW_MONEY: return "Infinite Money";
    case CHEAT_ROW_POWER: return "Infinite Power";
    case CHEAT_ROW_BUILD: return "Instant Build";
    case CHEAT_ROW_SUPER: return "Instant Superweapon";
    case CHEAT_ROW_REVEAL: return "Reveal Map";
    case CHEAT_ROW_GOD: return "Invincible Units";
    case CHEAT_ROW_KILL: return "Firepower x100";
    case CHEAT_ROW_ELITE: return "Elite Units";
    case CHEAT_ROW_AI: return "AI Takeover";
    case CHEAT_ROW_AI_PRODUCE: return "Produce / hold: engineer";
    case CHEAT_ROW_AI_EXPAND: return "AI Auto Expand";
    case CHEAT_ROW_AI_ATTACK: return stock_yuri ? "Attack / hold: idle tanks + disks" : "Attack / hold: send tanks";
    case CHEAT_ROW_FREE_BUILD: return "Free Build";
    case CHEAT_ROW_ENEMY_NO_POWER: return "Enemy Blackout";
    case CHEAT_ROW_ENEMY_BROKE: return "Drain Enemy Funds";
    case CHEAT_ROW_ADD_10K: return "+10,000 Money";
    case CHEAT_ROW_ADD_100K: return "+100,000 Money";
    case CHEAT_ROW_RUSH: return "Finish Current Production";
    case CHEAT_ROW_READY_SUPERS: return "Ready / hold for nukes & more";
    case CHEAT_ROW_NUKE: return "Destroy All Enemies";
    case CHEAT_ROW_WIN: return "Instant Win";
    case CHEAT_ROW_CHEATS_OFF: return "Turn Off All Cheats";
    }
    return "";
}
static int row_checked(int row) {
    switch (row) {
    case CHEAT_ROW_MONEY: return g_cheats.infinite_money;
    case CHEAT_ROW_POWER: return g_cheats.infinite_power;
    case CHEAT_ROW_BUILD: return g_cheats.instant_build;
    case CHEAT_ROW_SUPER: return g_cheats.instant_supers;
    case CHEAT_ROW_REVEAL: return g_cheats.reveal_map;
    case CHEAT_ROW_GOD: return g_cheats.god_mode;
    case CHEAT_ROW_KILL: return g_cheats.one_hit_kill;
    case CHEAT_ROW_ELITE: return g_cheats.elite_units;
    case CHEAT_ROW_AI: return g_cheats.ai_takeover;
    case CHEAT_ROW_AI_LEVEL: return g_cheats.ai_takeover;
    case CHEAT_ROW_AI_PRODUCE: return g_cheats.ai_produce;
    case CHEAT_ROW_AI_EXPAND: return g_cheats.ai_expand;
    case CHEAT_ROW_AI_ATTACK: return g_cheats.ai_attack;
    case CHEAT_ROW_FREE_BUILD: return g_cheats.free_build;
    case CHEAT_ROW_ENEMY_NO_POWER: return g_cheats.enemy_no_power;
    case CHEAT_ROW_ENEMY_BROKE: return g_cheats.enemy_broke;
    }
    return 0;
}

void hle_cheats_draw(SDL_Renderer *ren, int w, int h) {
    if (!ren || !in_battle()) return;
    int s = ui_scale(w, h);

    if (!g_panel_open) {
        SDL_Rect b;
        button_rect(w, h, &b);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 18, 34, 58, 115);
        SDL_RenderFillRect(ren, &b);
        SDL_SetRenderDrawColor(ren, 210, 180, 90, 150);
        SDL_RenderDrawRect(ren, &b);
        int bx = b.x + 8 * s, bw = b.w - 16 * s;
        SDL_SetRenderDrawColor(ren, 255, 228, 150, 190);
        SDL_Rect l1 = { bx, b.y + 7 * s, bw, 2 * s };
        SDL_Rect l2 = { bx, b.y + 13 * s, bw, 2 * s };
        SDL_Rect l3 = { bx, b.y + 19 * s, bw, 2 * s };
        SDL_RenderFillRect(ren, &l1);
        SDL_RenderFillRect(ren, &l2);
        SDL_RenderFillRect(ren, &l3);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        if (g_cheats.ai_takeover) {
            ensure_font(16 * s);
            if (g_font) {
                char buf[96];
                snprintf(buf, sizeof(buf), g_cjk ? "AI接管中 · %s" : "AI ON · %s",
                         g_cjk ? ai_level_zh(g_cheats.ai_level) : ai_level_en(g_cheats.ai_level));
                draw_text(ren, buf, b.x, b.y + b.h + 6 * s, (SDL_Color){ 255, 224, 130, 235 });
            }
        }
        return;
    }

    ensure_font(18 * s);
    if (!g_font) return;

    SDL_Rect p;
    panel_rect(w, h, &p);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 14, 22, 34, 232);
    SDL_RenderFillRect(ren, &p);
    SDL_SetRenderDrawColor(ren, 210, 180, 90, 235);
    SDL_RenderDrawRect(ren, &p);

    char title[64];
    snprintf(title, sizeof(title), g_cjk ? "作弊菜单  %d / %d" : "CHEATS  %d / %d",
             g_page + 1, CHEAT_PAGE_COUNT);
    if (g_page==0 && g_cheats.instant_build)
        snprintf(title,sizeof title,"%s",g_cjk ? "侧栏长按暂停 · 再长按减一" : "Hold to pause, hold again to cancel");
    if (g_page == 1 && order_page == g_page && order_until && (int32_t)(order_until-SDL_GetTicks())>0)
        snprintf(title,sizeof title,"%s",order_result ? (g_cjk ? "工程师已加入队列" : "Engineer queued")
                                                     : (g_cjk ? "工程师未入队 · 检查兵营" : "Engineer unavailable"));
    if (g_page == 1 && hunt_until && (int32_t)(hunt_until-SDL_GetTicks())>0)
        snprintf(title,sizeof title,g_cjk ? "搜索进攻 · 已下令 %d 个单位" : "Hunt: %d units ordered",hunt_sent);
    if (g_page==4)
        snprintf(title,sizeof title,"%s",g_cjk ? "点击领取超武 · 从侧栏选目标" : "Tap to grant, then target from sidebar");
    if ((g_page==2 || g_page==4) && special_until && (int32_t)(special_until-SDL_GetTicks())>0)
        snprintf(title,sizeof title,g_cjk ? "超武 %d 项 · 从侧栏选目标" : "Specials: %d - use sidebar",special_count);
    if (g_page == 3) {
        const char *msg = g_cjk ? "长按开关连产 · 侧栏长按暂停或减一" : "Hold to start/stop repeat";
        if (order_page == g_page && order_until && (int32_t)(order_until - SDL_GetTicks()) > 0)
            msg = order_result ? (g_cjk ? "已提交生产" : "Order submitted")
                               : order_missing_plant ? (g_cjk ? "未入队 · 请先建成尤里战车工厂" : "Build a Yuri War Factory first")
                               : (g_cjk ? "无法生产 · 检查阵营、科技或队列" : "Unavailable or queue full");
        snprintf(title, sizeof title, "%s", msg);
    }
    int tw = 0, th = 0;
    TTF_SizeUTF8(g_font, title, &tw, &th);
    draw_text(ren, title, p.x + (p.w - tw) / 2,
              p.y + (CHEAT_HEADER_H * s - th) / 2,
              (SDL_Color){ 255, 228, 150, 255 });

    for (int row = 0; row < CHEAT_PAGE_ROWS; row++) {
        int item = g_page * CHEAT_PAGE_ROWS + row;
        if (item >= CHEAT_ROW_COUNT) break;
        int y = p.y + (CHEAT_HEADER_H + row * CHEAT_ROW_H) * s;
        int on = row_checked(item);
        int is_action = item >= CHEAT_ROW_ADD_10K;
        int pressed = g_pressed == row;
        if (on || pressed || is_action) {
            SDL_Rect hl = { p.x + 6 * s, y + 3 * s, p.w - 12 * s, (CHEAT_ROW_H - 6) * s };
            if (is_action)
                SDL_SetRenderDrawColor(ren, pressed ? 108 : 75, pressed ? 77 : 57, 28, pressed ? 235 : 175);
            else
                SDL_SetRenderDrawColor(ren, on ? 28 : 40, on ? 80 : 70, on ? 130 : 110, pressed ? 230 : 170);
            SDL_RenderFillRect(ren, &hl);
        }
        if (!is_action) {
            int bx = p.x + 18 * s, by = y + 13 * s, bs = 18 * s;
            SDL_Rect box = { bx, by, bs, bs };
            SDL_SetRenderDrawColor(ren, 200, 200, 200, 240);
            SDL_RenderDrawRect(ren, &box);
            if (on) {
                SDL_Rect in = { bx + 4 * s, by + 4 * s, bs - 8 * s, bs - 8 * s };
                SDL_SetRenderDrawColor(ren, 120, 235, 140, 255);
                SDL_RenderFillRect(ren, &in);
            }
        }
        char label_buf[96];
        const char *label = g_cjk ? row_label_zh(item) : row_label_en(item);
        if (item == CHEAT_ROW_AI) {
            label = g_cjk ? (g_cheats.ai_takeover ? "AI接管：开启中" : "AI接管：关闭")
                          : (g_cheats.ai_takeover ? "AI Takeover: ON" : "AI Takeover: OFF");
        } else if (item >= CHEAT_ROW_SPECIAL) {
            static const char *zh[] = {"核弹","铁幕装置","闪电风暴","超时空传送","心灵控制器","基因突变器","领取全部可用超武"};
            static const char *en[] = {"Nuclear Missile","Iron Curtain","Lightning Storm","Chronosphere","Psychic Dominator","Genetic Mutator","Grant all available"};
            label = (g_cjk ? zh : en)[item-CHEAT_ROW_SPECIAL];
            /* Granting a weapon must never silently drop army protection. */
            if (item == CHEAT_ROW_SPECIAL + 3 && g_cheats.god_mode)
                label = g_cjk ? "超时空传送 · 使用前关闭全军无敌"
                              : "Chronosphere: turn off God Mode first";
        } else if (item >= CHEAT_ROW_ORDER) {
            unsigned choice = item-CHEAT_ROW_ORDER;
            label = faction==6 ? (g_cjk ? zb_zh : zb_en)[choice] : faction>=4 ? (g_cjk ? china_zh : china_en)[choice] : faction==3 ? (g_cjk ? yuri_zh : yuri_en)[choice] : (g_cjk ? order_zh : order_en)[choice];
            if (repeat_choice[order_lane(choice)] == choice+1) {
                if (choice==7)
                    snprintf(label_buf,sizeof label_buf,"%s",g_cjk ? "基地车 · 等待生产一辆" : "MCV · waiting for factory");
                else
                    snprintf(label_buf,sizeof label_buf,g_cjk ? "%s · 连续" : "%s · Repeat",label);
                label = label_buf;
            }
        } else if (item == CHEAT_ROW_FOCUS) {
            static const char *zh[] = {"分类加速：关闭", "分类加速：战车", "分类加速：飞机", "分类加速：建筑","分类加速：步兵"};
            static const char *en[] = {"Rush: Off", "Rush: Vehicles", "Rush: Aircraft", "Rush: Buildings","Rush: Infantry"};
            label = (g_cjk ? zh : en)[g_cheats.production_focus];
        } else if (item == CHEAT_ROW_AI_LEVEL) {
            snprintf(label_buf, sizeof(label_buf), g_cjk ? "AI强度：%s" : "AI Strength: %s",
                     g_cjk ? ai_level_zh(g_cheats.ai_level) : ai_level_en(g_cheats.ai_level));
            label = label_buf;
        }
        if (pending_action(item)) {
            snprintf(label_buf, sizeof label_buf, g_cjk ? "再次点击确认 · %s" : "Confirm · %s",
                     g_cjk ? row_label_zh(item) : row_label_en(item));
            label = label_buf;
        }
        int lw = 0, lh = 0;
        TTF_SizeUTF8(g_font, label, &lw, &lh);
        SDL_Color col = is_action ? (SDL_Color){ 255, 228, 150, 255 }
                                  : (SDL_Color){ 235, 238, 242, 255 };
        if (is_action)
            draw_text(ren, label, p.x + (p.w - lw) / 2, y + (CHEAT_ROW_H * s - lh) / 2, col);
        else
            draw_text(ren, label, p.x + 52 * s, y + (CHEAT_ROW_H * s - lh) / 2, col);
    }

    static const char *zh[] = {"基础", "AI 战术", "即时操作", "生产指令", "超武"};
    static const char *en[] = {"Basics", "AI", "Actions", "Orders", "Supers"};
    int width = p.w / CHEAT_PAGE_COUNT;
    for (int tab = 0; tab < CHEAT_PAGE_COUNT; tab++) {
        SDL_Rect foot = {p.x + tab*width + 3*s, p.y+p.h-CHEAT_FOOTER_H*s,
                         width-6*s, (CHEAT_FOOTER_H-3)*s};
        int active = tab == g_page || g_pressed == CHEAT_PRESS_PAGE + tab;
        SDL_SetRenderDrawColor(ren, active ? 108 : 25, active ? 79 : 43, active ? 30 : 62, 255);
        SDL_RenderFillRect(ren,&foot);
        const char *caption = g_cjk ? zh[tab] : en[tab];
        TTF_SizeUTF8(g_font, caption, &tw, &th);
        draw_text(ren,caption,foot.x+(foot.w-tw)/2,foot.y+(foot.h-th)/2,
                  active ? (SDL_Color){255,228,150,255} : (SDL_Color){215,225,235,255});
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

void hle_trace_special_launch(uint32_t sc) {
#if defined(__APPLE__) && TARGET_OS_SIMULATOR
    if (!getenv("RA2_ORDER_TRACE") || !sc) return;
    uint32_t t=MEM32(sc+0x28);
    if(t && MEM32(sc+OFF_SUPER_OWNER)==MEM32(ADDR_PLAYER_HOUSE))
        fprintf(stderr,"[launch] %.24s ready=%d single=%d\n",(char*)hle_ptr(t+0x24),MEM8(sc+111),MEM8(sc+110));
#else
    (void)sc;
#endif
}
