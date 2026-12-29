/*
 * In-game version switcher: pick which 共和国之辉/尤里的复仇 rule package is
 * active. The choice is written to Documents/mode.txt and applied on the next
 * launch by hle_mode_apply_overrides(); the app exits after choosing so the
 * engine reloads the selected mixes cleanly.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <limits.h>
#include <math.h>
#include <sys/stat.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "win32hle.h"

typedef struct {
    const char *id;
    const char *label;
} ModeEntry;

static const ModeEntry k_modes[] = {
    { "YR",     "尤里的复仇" },
    { "RA2",    "原版" },
    { "GH",     "共和国之辉" },
    { "DDLYGH", "尤里版新共辉" },
    { "TR",     "第三帝国" },
    { "ZDYT",   "防守模式1" },
    { "MO",     "心灵终结(试验)" },
    { "TECH40", "科技时代4.0" },
    { "TECH27", "红警2科技时代2.7" },
    { "YF",     "超级要塞2.0(试验)" },
    { "ZB49",   "争霸4.9极限防守(试验)" },
};
#define MODE_COUNT ((int)(sizeof(k_modes) / sizeof(k_modes[0])))

static void mode_file_path(char *out, size_t n) {
    const char *env = getenv("RA2_MODE_FILE");
    if (env && *env) { snprintf(out, n, "%s", env); return; }
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    const char *home = getenv("HOME");
    snprintf(out, n, "%s/Documents/mode.txt", home ? home : ".");
#else
    snprintf(out, n, "mode.txt");
#endif
}

static int mode_id_valid(const char *id) {
    for (int i = 0; i < MODE_COUNT; i++)
        if (!strcmp(id, k_modes[i].id)) return 1;
    return 0;
}

void hle_mode_read(char *out, size_t n) {
    char path[PATH_MAX];
    mode_file_path(path, sizeof path);
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (f) {
        if (fscanf(f, "%31s", out) != 1) out[0] = 0;
        fclose(f);
    }
    if (!mode_id_valid(out)) snprintf(out, n, "GH");
}

static int mode_write(const char *id) {
    char path[PATH_MAX];
    mode_file_path(path, sizeof path);
    FILE *f = fopen(path, "w");
    if (!f) return 0;
    fprintf(f, "%s\n", id);
    fclose(f);
    return 1;
}

static uint8_t *mode_read_file(const char *path, size_t *out_len);

/* ------------------------------------------------------- per-mode settings
 * YR persists the skirmish map/mode, slots and game options in one shared
 * Documents/RA2MD.ini.  Switching from ZB49 (GameMode=41) to a stock YR map
 * (GameMode=1), or the other way around, therefore silently kept the old
 * map list; ZB49 could even start and end in three seconds.  Keep one full
 * snapshot of RA2MD.ini per mode and restore it atomically at launch.
 */
static void mode_dir(char *out, size_t n) {
    char path[PATH_MAX];
    mode_file_path(path, sizeof path);
    char *slash = strrchr(path, '/');
    if (slash) { *slash = 0; snprintf(out, n, "%s", path); }
    else snprintf(out, n, ".");
}

static void mode_active_ini_path(char *out, size_t n) {
    char dir[PATH_MAX];
    mode_dir(dir, sizeof dir);
    snprintf(out, n, "%s/RA2MD.ini", dir);
}

static void mode_profile_path(const char *id, char *out, size_t n) {
    char dir[PATH_MAX];
    mode_dir(dir, sizeof dir);
    snprintf(out, n, "%s/ra2_mode_%s_settings.ini", dir, id);
}

static void mode_last_path(char *out, size_t n) {
    char dir[PATH_MAX];
    mode_dir(dir, sizeof dir);
    snprintf(out, n, "%s/ra2_mode_last.txt", dir);
}

static int mode_copy_file(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    if (!in) return 0;
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", dst);
    FILE *out = fopen(tmp, "wb");
    if (!out) { fclose(in); return 0; }
    char buf[65536];
    size_t n;
    int ok = 1;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, n, out) != n) { ok = 0; break; }
    if (ferror(in)) ok = 0;
    if (fclose(out) != 0) ok = 0;
    fclose(in);
    if (!ok || rename(tmp, dst) != 0) { unlink(tmp); return 0; }
    return 1;
}

static void mode_profile_save(const char *id) {
    if (!mode_id_valid(id)) return;
    char active[PATH_MAX], profile[PATH_MAX];
    mode_active_ini_path(active, sizeof active);
    mode_profile_path(id, profile, sizeof profile);
    if (access(active, R_OK) == 0 && mode_copy_file(active, profile))
        fprintf(stderr, "[mode] saved settings for %s\n", id);
}

static void mode_last_read(char *out, size_t n) {
    char path[PATH_MAX];
    out[0] = 0;
    mode_last_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (f) {
        if (fscanf(f, "%31s", out) != 1) out[0] = 0;
        fclose(f);
    }
    if (!mode_id_valid(out)) out[0] = 0;
}

static void mode_last_write(const char *id) {
    char path[PATH_MAX];
    mode_last_path(path, sizeof path);
    FILE *f = fopen(path, "w");
    if (f) { fprintf(f, "%s\n", id); fclose(f); }
}

/* Replace only the [Skirmish] section, leaving audio/video/user sections
 * alone.  The defaults are valid for a fresh write from the bundle INI. */
static int mode_skirmish_reset(const char *path, const char *id) {
    size_t len = 0;
    uint8_t *raw = mode_read_file(path, &len);
    char block[1024];
    int zb = !strcmp(id, "ZB49");
    int mo = !strcmp(id,"MO");
    int duel = zb || mo || !strcmp(id,"RA2") || !strcmp(id,"TECH27");
    const char *slot2 = duel ? "Slot02=1,-2,-2" : "Slot02=6,1,-2";
    const char *slot3 = duel ? "Slot03=1,-2,-2" : "Slot03=6,2,-2";
    int n = snprintf(block, sizeof block,
        "[Skirmish]\r\nGameMode=%d\r\nScenIndex=%d\r\nGameSpeed=1\r\n"
        "Credits=%d\r\nUnitCount=10\r\nShortGame=no\r\n"
        "SuperWeaponsAllowed=yes\r\nBuildOffAlly=yes\r\nMCVRepacks=yes\r\n"
        "CratesAppear=yes\r\nSlot01=6,0,-2\r\n%s\r\n%s\r\n"
        "Slot04=1,-2,-2\r\nSlot05=1,-2,-2\r\n"
        "Slot06=1,-2,-2\r\nSlot07=1,-2,-2\r\n",
        zb ? 41 : 1, mo ? 91 : duel ? 0 : 33, zb ? 20000 : 10000, slot2, slot3);
    if (n <= 0 || (size_t)n >= sizeof block) { free(raw); return 0; }

    size_t start = (size_t)-1, end = len;
    size_t at = 0;
    while (raw && at < len) {
        size_t line = at;
        while (at < len && raw[at] != '\n') at++;
        if (at < len) at++;
        char *p = (char *)raw + line;
        while (p < (char *)raw + at && (*p == ' ' || *p == '\t')) p++;
        if (p + 10 <= (char *)raw + at && !strncasecmp(p, "[Skirmish]", 10)) {
            start = line;
            while (at < len) {
                size_t ls = at;
                while (at < len && raw[at] != '\n') at++;
                if (at < len) at++;
                char *q = (char *)raw + ls;
                while (q < (char *)raw + at && (*q == ' ' || *q == '\t')) q++;
                if (q < (char *)raw + at && *q == '[') { end = ls; break; }
            }
            if (end == len) end = len;
            break;
        }
    }
    if (start == (size_t)-1) { start = len; end = len; }

    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) { free(raw); return 0; }
    int ok = 1;
    if (start && fwrite(raw, 1, start, f) != start) ok = 0;
    if (ok && fwrite(block, 1, (size_t)n, f) != (size_t)n) ok = 0;
    if (ok && end < len && fwrite(raw + end, 1, len - end, f) != len - end) ok = 0;
    if (fclose(f) != 0) ok = 0;
    free(raw);
    if (!ok || rename(tmp, path) != 0) { unlink(tmp); return 0; }
    return 1;
}

/* SkirmishCountry is stored in [MultiPlayer] Side=, outside [Skirmish].
 * A new mode must not inherit a country name which may not exist there
 * (for example RA2 has no YuriCountry).  First visits start at Americans;
 * later visits restore the country from that mode's full saved profile. */
static int mode_reset_player_side(const char *path) {
    FILE *in = fopen(path, "r");
    if (!in) return 0;
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *out = fopen(tmp, "w");
    if (!out) { fclose(in); return 0; }
    char line[1024];
    int in_mp = 0, changed = 0;
    while (fgets(line, sizeof line, in)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '[') in_mp = !strncasecmp(p, "[MultiPlayer]", 12);
        else if (in_mp && !strncasecmp(p, "Side=", 5)) {
            fputs("Side=Americans\r\n", out);
            changed = 1;
            continue;
        }
        fputs(line, out);
    }
    fclose(in);
    if (fclose(out) != 0) changed = 0;
    if (!changed || rename(tmp, path) != 0) { unlink(tmp); return 0; }
    return 1;
}

/* Recover only an entirely closed skirmish, leaving LAN and live slots alone.
 * Policy 0 repairs TECH40 Terror Island, 1 allows YR modes 1/9,
 * 2 only repairs standard battle (never custom ZB49/YF modes). */
static int recover_closed_slots(const char *path, int yr) {
    FILE *in = fopen(path, "rb");
    if (!in) return 0;
    char line[1024];
    int section = 0, mode = 0, map = 0, mask = 0;
    long first = -1, scenario = -1;
    while (fgets(line, sizeof line, in)) {
        size_t n = strlen(line);
        if (n == sizeof line - 1 && line[n-1] != '\n') goto unchanged;
        line[strcspn(line, "\r\n")] = 0;
        if (*line == '[') {
            if (section) break;
            section = !strcasecmp(line, "[Skirmish]");
        } else if (section) {
            if (!strncasecmp(line, "GameMode=", 9)) mode = !strcmp(line+9, "1") || (yr == 1 && !strcmp(line+9, "9"));
            if (!strncasecmp(line, "ScenIndex=", 10)) {
                map = yr ? (line[10] && !line[10+strspn(line+10,"0123456789")]) : !strcmp(line+10, "40");
                scenario = ftell(in) - (long)n + 10;
            }
            if (!strncasecmp(line, "Slot0", 5)) {
                if (line[5] < '1' || line[5] > '7' || strcmp(line+6, "=1,-2,-2")) goto unchanged;
                int bit = 1 << (line[5]-'1');
                if (mask & bit) goto unchanged;
                mask |= bit;
                if (bit == 1) first = ftell(in) - (long)n + 7;
            }
        }
    }
    if (ferror(in) || !map || !mode || mask != 127 || first < 0 || scenario < 0) goto unchanged;
    rewind(in);
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *out = fopen(tmp, "wb");
    if (!out) goto unchanged;
    long pos = 0;
    int ch;
    while ((ch = fgetc(in)) != EOF) {
        /* Terror Island clears even a single opponent on dialog open.
           Restore the known playable Siege map and keep the game options. */
        if (!yr && (pos == scenario || pos == scenario + 1)) ch = '3';
        if (pos == first) fputs(yr ? "4,-2,-2" : "6,0,-2", out);
        if (pos < first || pos >= first + 7) fputc(ch, out);
        pos++;
    }
    int ok = !ferror(in) && !ferror(out) && pos >= first + 7;
    fclose(in);
    if (fclose(out) || !ok || rename(tmp, path)) { unlink(tmp); return 0; }
    return 1;
unchanged:
    fclose(in);
    return 0;
}

static void mode_settings_activate(const char *id) {
    char last[32];
    mode_last_read(last, sizeof last);
    if (!last[0]) {
        /* First launch after installing this change: keep the current INI so
         * an in-progress setup is not disturbed.  From here on every switch
         * gets its own saved profile. */
        mode_last_write(id);
        fprintf(stderr, "[mode] settings profile tracking starts at %s\n", id);
        return;
    }
    if (!strcmp(last, id)) return;

    mode_profile_save(last);        /* capture the outgoing mode's latest settings */
    char active[PATH_MAX], profile[PATH_MAX];
    mode_active_ini_path(active, sizeof active);
    mode_profile_path(id, profile, sizeof profile);
    if (access(profile, R_OK) == 0) {
        if (mode_copy_file(profile, active))
            fprintf(stderr, "[mode] restored settings profile for %s\n", id);
    } else {
        /* First visit: begin with mode-safe skirmish defaults. */
        if (mode_skirmish_reset(active, id)) {
            mode_reset_player_side(active);
            mode_profile_save(id);
            fprintf(stderr, "[mode] seeded settings profile for %s\n", id);
        } else {
            fprintf(stderr, "[mode] could not seed settings profile for %s\n", id);
        }
    }
    mode_last_write(id);
}

static const char *mode_label(const char *id) {
    for (int i = 0; i < MODE_COUNT; i++)
        if (!strcmp(id, k_modes[i].id)) return k_modes[i].label;
    return "共和国之辉";
}

/* ------------------------------------------------------- mode mix merging */
/*
 * YR looks rule files up in expandmd01.mix before expandmd97/02, so simply
 * replacing expandmd97 with a mode package leaves the base YR rulesmd in
 * charge (the version switch looked like a no-op). expandmd01 also holds
 * shared UI/palette/map files that must stay available. At launch we merge
 * the selected mode package over a copy of expandmd01 and point the override
 * at that cached merged archive: the mode's rulesmd/artmd and custom assets
 * win, while everything else from expandmd01 remains.
 */

#define MODE_LOCALDB_ID 0x366e051fu

typedef struct {
    uint32_t id;
    uint8_t *data;
    uint32_t size;
} ModeMixEntry;

typedef struct {
    uint32_t flags;
    uint16_t count;
    ModeMixEntry *entries;
} ModeMix;

static uint32_t mix_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t mix_rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static void mix_wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void mix_wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}

static uint8_t *mode_read_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz < 10 || sz > 200 * 1024 * 1024L) { fclose(f); return NULL; }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) { free(buf); return NULL; }
    *out_len = got;
    return buf;
}

static int mode_mix_parse(uint8_t *raw, size_t len, ModeMix *m) {
    memset(m, 0, sizeof *m);
    if (len < 10) return 0;
    m->flags = mix_rd32(raw);
    m->count = mix_rd16(raw + 4);
    size_t hdr = 10u + (size_t)m->count * 12u;
    if (hdr > len) return 0;
    m->entries = (ModeMixEntry *)calloc(m->count ? m->count : 1, sizeof *m->entries);
    if (!m->entries) return 0;
    for (int i = 0; i < (int)m->count; i++) {
        const uint8_t *e = raw + 10 + i * 12;
        uint32_t id = mix_rd32(e), off = mix_rd32(e + 4), size = mix_rd32(e + 8);
        if ((uint64_t)hdr + off + size > (uint64_t)len) {
            free(m->entries);
            m->entries = NULL;
            m->count = 0;
            return 0;
        }
        m->entries[i].id = id;
        m->entries[i].data = raw + hdr + off;
        m->entries[i].size = size;
    }
    return 1;
}

static int mode_db_has_name(const uint8_t *names, size_t len, const char *nm, size_t nmlen) {
    size_t p = 0;
    while (p < len) {
        const char *cur = (const char *)names + p;
        size_t l = strnlen(cur, len - p);
        if (l >= len - p) break;
        if (l == nmlen && strncasecmp(cur, nm, nmlen) == 0) return 1;
        p += l + 1;
    }
    return 0;
}

/* Merge the file-name lists of two local mix databases so the merged archive
 * keeps both base and mode names discoverable. */
static uint8_t *mode_merge_localdb(const uint8_t *base, uint32_t blen,
                                   const uint8_t *add, uint32_t alen, uint32_t *out_len) {
    if (!base || blen < 52 || !add || alen <= 52) return NULL;
    size_t nbase = blen - 52;
    size_t nadd = alen - 52;
    size_t cap = 52 + nbase + nadd + 1;
    uint8_t *out = (uint8_t *)malloc(cap);
    if (!out) return NULL;
    memcpy(out, base, 52);
    memcpy(out + 52, base + 52, nbase);
    size_t used = nbase;
    if (used == 0 || out[52 + used - 1] != 0) out[52 + used++] = 0;
    uint32_t count = mix_rd32(base + 48);
    size_t p = 0;
    while (p < nadd) {
        const uint8_t *nm = add + 52 + p;
        size_t l = strnlen((const char *)nm, nadd - p);
        if (l >= nadd - p) break;
        if (l > 0 && !(l == strlen("local mix database.dat") &&
                       strncasecmp((const char *)nm, "local mix database.dat", l) == 0) &&
            !mode_db_has_name(out + 52, used, (const char *)nm, l)) {
            if (52 + used + l + 1 > cap) break;
            memcpy(out + 52 + used, nm, l);
            used += l;
            out[52 + used++] = 0;
            count++;
        }
        p += l + 1;
    }
    mix_wr32(out + 32, (uint32_t)(52 + used));
    mix_wr32(out + 48, count);
    *out_len = (uint32_t)(52 + used);
    return out;
}

/* MixFileClass looks entries up with a binary search using signed 32-bit ID
 * order; appending mode entries unsorted makes ARTMD.INI etc. unfindable. */
static int mode_entry_cmp(const void *a, const void *b) {
    int32_t ia = (int32_t)((const ModeMixEntry *)a)->id;
    int32_t ib = (int32_t)((const ModeMixEntry *)b)->id;
    return (ia > ib) - (ia < ib);
}

/* Layer several MIX archives into one snapshot: later layers override earlier
 * ones by file ID, and their local name databases are merged. This lets a
 * total conversion's packs live inside the single expandmd01.mix the engine
 * is known to mount first. */
/* DDLYGH China uses Side=Nod. Its building planner must use Nod (1)
 * rather than the unsupported fourth side. Only edit the cached rules. */
static unsigned china_planning_side(uint8_t *data, size_t size) {
    const char key[]="AIBasePlanningSide=3";
    const size_t len=sizeof key-1;
    unsigned changes=0;
    for (size_t i=0;i+len<=size;i++) {
        if (i && data[i-1]!='\n') continue;
        if (memcmp(data+i,key,len)) continue;
        if (i+len<size && !strchr(" ;\t\r\n",data[i+len])) continue;
        data[i+len-1]='1';
        ++changes;
    }
    return changes;
}

static int mode_build_merged_layers(const char *const *paths, int nlayers, const char *out_path, const char *mode) {
    int ok = 0;
    uint8_t **raws = (uint8_t **)calloc((size_t)nlayers, sizeof *raws);
    size_t *lens = (size_t *)calloc((size_t)nlayers, sizeof *lens);
    ModeMix *mixes = (ModeMix *)calloc((size_t)nlayers, sizeof *mixes);
    ModeMixEntry *ents = NULL;
    int n = 0, cap = 0;
    uint8_t *ldb = NULL;
    uint32_t ldb_len = 0;
    int ldb_owned = 0;
    uint8_t *out = NULL;
    uint32_t out_flags = 0;
    if (!raws || !lens || !mixes || nlayers <= 0) goto done;

    for (int i = 0; i < nlayers; i++) {
        raws[i] = mode_read_file(paths[i], &lens[i]);
        if (!raws[i]) goto done;
        if (!mode_mix_parse(raws[i], lens[i], &mixes[i])) goto done;
        if (i == 0) out_flags = mixes[i].flags;
        if (n + (int)mixes[i].count + 4 > cap) {
            int ncap = n + (int)mixes[i].count + 64;
            ModeMixEntry *ne = (ModeMixEntry *)realloc(ents, (size_t)ncap * sizeof *ne);
            if (!ne) goto done;
            ents = ne;
            cap = ncap;
        }
        for (int k = 0; k < (int)mixes[i].count; k++) {
            ModeMixEntry me = mixes[i].entries[k];
            if (me.id == MODE_LOCALDB_ID) {
                if (!ldb_len) {
                    ldb = me.data;
                    ldb_len = me.size;
                    ldb_owned = 0;
                } else {
                    uint32_t nl = 0;
                    uint8_t *m = mode_merge_localdb(ldb, ldb_len, me.data, me.size, &nl);
                    if (m) {
                        if (ldb_owned) free(ldb);
                        ldb = m;
                        ldb_len = nl;
                        ldb_owned = 1;
                    }
                }
                continue;
            }
            int found = -1;
            for (int q = 0; q < n; q++)
                if (ents[q].id == me.id) { found = q; break; }
            if (found >= 0) ents[found] = me;
            else ents[n++] = me;
        }
    }
    if (ldb_len) {
        int found = -1;
        for (int q = 0; q < n; q++)
            if (ents[q].id == MODE_LOCALDB_ID) { found = q; break; }
        if (found >= 0) { ents[found].data = ldb; ents[found].size = ldb_len; }
        else if (n < cap) {
            ents[n].id = MODE_LOCALDB_ID;
            ents[n].data = ldb;
            ents[n].size = ldb_len;
            n++;
        }
    }
    if (n > 0xffff) goto done;
    qsort(ents, (size_t)n, sizeof *ents, mode_entry_cmp);
    size_t hdr = 10u + (size_t)n * 12u;
    uint64_t body64 = 0;
    for (int k = 0; k < n; k++) body64 += ents[k].size;
    if (body64 > 0x7fffffffu) goto done;
    size_t total = hdr + (size_t)body64;
    out = (uint8_t *)malloc(total);
    if (!out) goto done;
    mix_wr32(out, out_flags);
    mix_wr16(out + 4, (uint16_t)n);
    mix_wr32(out + 6, (uint32_t)body64);
    size_t off = 0;
    for (int k = 0; k < n; k++) {
        uint8_t *e = out + 10 + k * 12;
        mix_wr32(e, ents[k].id);
        mix_wr32(e + 4, (uint32_t)off);
        mix_wr32(e + 8, ents[k].size);
        if (ents[k].size) memcpy(out + hdr + off, ents[k].data, ents[k].size);
        if (!strcmp(mode,"DDLYGH") && ents[k].id==0x8218F9F4u) {
            unsigned changes=china_planning_side(out+hdr+off,ents[k].size);
            fprintf(stderr,"[mode] China building planner entries updated: %u\n",changes);
        }
        off += ents[k].size;
    }
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s.tmp", out_path);
    FILE *f = fopen(tmp, "wb");
    if (!f) goto done;
    size_t wr = fwrite(out, 1, total, f);
    int cerr = fclose(f);
    if (wr != total || cerr != 0) { unlink(tmp); goto done; }
    if (rename(tmp, out_path) != 0) { unlink(tmp); goto done; }
    ok = 1;
done:
    if (ldb_owned) free(ldb);
    free(out);
    free(ents);
    for (int i = 0; i < nlayers; i++) {
        if (mixes) free(mixes[i].entries);
        if (raws) free(raws[i]);
    }
    free(mixes);
    free(raws);
    free(lens);
    return ok;
}

static void mode_cache_paths(const char *id, char *cache, size_t nc, char *stamp, size_t ns) {
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    const char *home = getenv("HOME");
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s/Documents", home ? home : ".");
#else
    const char *tmp = getenv("TMPDIR");
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", (tmp && *tmp) ? tmp : "/tmp");
    size_t dl = strlen(dir);
    while (dl > 1 && dir[dl - 1] == '/') dir[--dl] = 0;
#endif
    snprintf(cache, nc, "%s/ra2_mode_%s_merged.mix", dir, id);
    snprintf(stamp, ns, "%s/ra2_mode_%s_merged%s.stamp", dir, id, !strcmp(id,"DDLYGH") ? "_planner1" : "");
}

static int mode_layers_signature(const char *const *paths, int nlayers,
                                 long long *total_size, long long *total_mtime) {
    long long sz = 0, mt = 0;
    for (int i = 0; i < nlayers; i++) {
        struct stat st;
        if (stat(paths[i], &st) != 0) return 0;
        sz += (long long)st.st_size;
        mt += (long long)st.st_mtime;
    }
    *total_size = sz;
    *total_mtime = mt;
    return 1;
}

static int mode_merged_ready(const char *const *paths, int nlayers,
                             const char *cache, const char *stamp) {
    struct stat sc;
    long long sz = 0, mt = 0;
    if (!mode_layers_signature(paths, nlayers, &sz, &mt)) return 0;
    if (stat(cache, &sc) != 0) return 0;
    FILE *f = fopen(stamp, "r");
    if (!f) return 0;
    char ver[32] = {0};
    long long bs = 0, bm = 0, bn = 0;
    int got = fscanf(f, "%31s %lld %lld %lld", ver, &bs, &bm, &bn);
    fclose(f);
    if (got != 4 || strcmp(ver, "mergev6") != 0) return 0;
    return bs == sz && bm == mt && bn == (long long)nlayers;
}

static void mode_write_stamp(const char *const *paths, int nlayers, const char *stamp) {
    long long sz = 0, mt = 0;
    if (!mode_layers_signature(paths, nlayers, &sz, &mt)) return;
    FILE *f = fopen(stamp, "w");
    if (!f) return;
    fprintf(f, "mergev6 %lld %lld %d\n", sz, mt, nlayers);
    fclose(f);
}

static void mode_pairs_apply(const char *game_root, const char *tag,
                             const char *pairs[][2], size_t n) {
    for (size_t i = 0; i < n; i++) {
        char path[PATH_MAX];
        snprintf(path, sizeof path, "%s/%s", game_root, pairs[i][1]);
        if (access(path, R_OK) == 0)
            hle_file_override_set(pairs[i][0], path);
        else
            fprintf(stderr, "[mode] %s asset missing: %s\n", tag, path);
    }
}

void hle_mode_apply_overrides(const char *game_root) {
    char id[32];
    hle_mode_read(id, sizeof id);
    mode_settings_activate(id);
    {
        int standard_only = !strcmp(id,"ZB49") || !strcmp(id,"YF");
        char active[PATH_MAX];
        mode_active_ini_path(active, sizeof active);
        if ((!strcmp(id,"TECH40") && recover_closed_slots(active,0)) ||
            recover_closed_slots(active, standard_only ? 2 : 1))
            mode_profile_save(id);
    }

    hle_file_override_clear();
    static const char *mo_only_files[] = {
        "MPBattleMO.ini", "MPCoopMO.ini", "MPFreeForAllMO.ini",
        "MPUnholyMO.ini", "MISSIONSMD.PKT"
    };
    for (size_t i = 0; i < sizeof mo_only_files / sizeof mo_only_files[0]; i++)
        hle_file_override_set(mo_only_files[i], NULL);

    /* Internal catalog must not be enumerated as a second map pack. */
    hle_file_override_set("yr_playable.pkt", NULL);
    /* Match the map pack bound below. Never feed YR-only maps to RA2. */
    int classic = !strcmp(id,"RA2") || !strcmp(id,"TECH27");
    int shared = !strcmp(id,"YR") || !strcmp(id,"GH") || !strcmp(id,"DDLYGH") ||
                 !strcmp(id,"TR") || !strcmp(id,"ZDYT");
    extern void hle_use_yr_icons(int enabled);
    hle_use_yr_icons(!strcmp(id, "YR"));
    int custom = !strcmp(id,"YF") || !strcmp(id,"ZB49");
    hle_use_standard_maps(custom ? 3 : classic ? 2 : (shared || !strcmp(id,"TECH40") || !strcmp(id,"MO")));
    hle_file_override_set("legacy_playable.pkt", NULL);
    if (classic) {
        static const char *pairs[][2] = {{"MISSIONSMD.PKT", "legacy_playable.pkt"}};
        mode_pairs_apply(game_root,id,pairs,1);
    } else if (custom) {
        static const char *pairs[][2] = {{"MISSIONSMD.PKT", "fs_playable.dat"}};
        mode_pairs_apply(game_root,id,pairs,1);
    } else if (shared) {
        /* Bonus maps 201..218 have no corresponding bundled scenarios.
         * Selecting them clears every opponent, even in the next game. */
        static const char *pairs[][2] = {
            {"MISSIONSMD.PKT", "yr_playable.pkt"},
        };
        mode_pairs_apply(game_root, id, pairs, sizeof pairs / sizeof pairs[0]);
    }

    /* The base multimd.mix is a 27-byte placeholder. These YR catalogs
     * also reference duel and Megawealth maps outside Maps/Standard. */
    if (shared || !strcmp(id, "TECH40")) {
        static const char *maps[][2] = {{"multimd.mix", "yf_multimd.mix"}};
        mode_pairs_apply(game_root, id, maps, 1);
    }

    /* Total conversions (MO/YF/ ZB49/TECH40/TECH27) were built against the
     * stock YR 1.001 data layout (flat encrypted mixes). The bundle's base
     * game is the Chinese 2025 HD repack whose mixes use a different layout
     * and carry extra HD shell assets in expandmd01; mixing the two breaks
     * palettes, dialogs and rules. Give those modes a clean stock YR base. */
    int stock_base = !strcmp(id, "MO") || !strcmp(id, "TECH40") ||
                     !strcmp(id, "TECH27") || !strcmp(id, "YF") ||
                     !strcmp(id, "ZB49");
    /* The repack's legacy GH package ships rules.ini/art.ini in expandmd97;
     * hide it in every mode so it cannot shadow the selected version. */
    hle_file_override_set("expandmd97.mix", NULL);
    hle_file_override_set("expandmd02.mix", NULL);
    if (stock_base) {
        hle_file_override_set("expandmd94.mix", NULL);
        hle_file_override_set("expandmd96.mix", NULL);
        hle_file_override_set("expandmd97.mix", NULL);
        hle_file_override_set("expandmd02.mix", NULL);
        static const char *stock_pairs[][2] = {
            { "ra2md.mix", "mo_base_ra2md.mix" },
            { "ra2.mix", "mo_base_ra2.mix" },
            { "mapsmd03.mix", "stock_mapsmd03.mix" },
        };
        mode_pairs_apply(game_root, "stock", stock_pairs,
                         sizeof stock_pairs / sizeof stock_pairs[0]);
    } else {
        /* Hide the legacy GH package and ZDYT alias; mode data now goes
         * through the merged expandmd01 so it is not shadowed by base rules. */
        hle_file_override_set("expandmd97.mix", NULL);
        hle_file_override_set("expandmd02.mix", NULL);
    }

    if (!strcmp(id, "MO")) {
        /* MO ships expandmo94..99; vanilla YR only scans expandmd##, alias
         * them into unused slots so they load over the stock base. */
        for (int i = 0; i < 6; i++) {
            char mo_path[PATH_MAX], logical[32];
            snprintf(mo_path, sizeof mo_path, "%s/mo%d.mix", game_root, 94 + i);
            snprintf(logical, sizeof logical, "expandmd%d.mix", 11 + i);
            if (access(mo_path, R_OK) == 0)
                hle_file_override_set(logical, mo_path);
            else
                fprintf(stderr, "[mode] MO asset missing: %s\n", mo_path);
        }
        static const char *pairs[][2] = {
            { "ra2md.csf", "mo_ra2md.csf" },
            { "language.mix", "mo_language.mix" },
            { "langmd.mix", "mo_langmd.mix" },
        };
        mode_pairs_apply(game_root, "MO", pairs, sizeof pairs / sizeof pairs[0]);
        /* These map-list helpers are part of the MO repair only.  Bind them
         * explicitly instead of leaving loose files in the app root where
         * another mode could see them. */
        for (size_t i = 0; i < sizeof mo_only_files / sizeof mo_only_files[0]; i++) {
            char path[PATH_MAX];
            snprintf(path, sizeof path, "%s/%s", game_root, !strcmp(mo_only_files[i],"MISSIONSMD.PKT") ? "mo_playable.dat" : mo_only_files[i]);
            if (access(path, R_OK) == 0) hle_file_override_set(mo_only_files[i], path);
            else fprintf(stderr, "[mode] MO map-list asset missing: %s\n", path);
        }
    } else if (!strcmp(id, "TECH40")) {
        static const char *pairs[][2] = {
            { "expandmd02.mix", "tech40_Expandmd02.mix" },
            { "expandmd03.mix", "tech40_Expandmd03.mix" },
            { "expandmd97.mix", "tech40_Expandmd97.mix" },
            { "expandmd98.mix", "tech40_Expandmd98.mix" },
            { "ecachemd99.mix", "tech40_Ecachemd99.mix" },
            { "language.mix", "tech40_language.mix" },
            { "langmd.mix", "tech40_langmd.mix" },
            { "ra2md.csf", "tech40_ra2md.csf" },
        };
        mode_pairs_apply(game_root, "TECH40", pairs, sizeof pairs / sizeof pairs[0]);
    } else if (!strcmp(id, "RA2")) {
        /* RA2 rules predate Yuri's Revenge and crash on maps that place
         * YR-only buildings, so serve the filtered RA2-compatible map pack. */
        static const char *pairs[][2] = {
            { "mapsmd03.mix", "mapsmd03_ra2.mix" },
        };
        mode_pairs_apply(game_root, "RA2", pairs, sizeof pairs / sizeof pairs[0]);
    } else if (!strcmp(id, "TECH27")) {
        static const char *pairs[][2] = {
            { "mapsmd03.mix", "mapsmd03_ra2.mix" },
            { "expandmd99.mix", "tech27_Expand99.mix" },
            { "ecachemd01.mix", "tech27_Ecache01.mix" },
            { "ecachemd02.mix", "tech27_Ecache02.mix" },
            { "ecachemd03.mix", "tech27_Ecache03.mix" },
            { "ecachemd04.mix", "tech27_Ecache04.mix" },
            { "ecache01.mix", "tech27_Ecache01.mix" },
            { "ecache02.mix", "tech27_Ecache02.mix" },
            { "ecache03.mix", "tech27_Ecache03.mix" },
            { "ecache04.mix", "tech27_Ecache04.mix" },
            { "language.mix", "tech27_language.mix" },
            { "ra2md.csf", "tech27_ra2md.csf" },
        };
        mode_pairs_apply(game_root, "TECH27", pairs, sizeof pairs / sizeof pairs[0]);
    } else if (!strcmp(id, "YF")) {
        static const char *pairs[][2] = {
            { "expandmd01.mix", "yf_base.mix" },
            { "expandmd99.mix", "yf_extra.mix" },
            { "multimd.mix", "yf_multimd.mix" },
            { "langmd.mix", "yf_langmd.mix" },
            { "language.mix", "yf_language.mix" },
            { "ares.mix", "yf_ares.mix" },
            { "ra2md.csf", "yf_ra2md.csf" },
            { "mapsmd03.mix", "yf_mapsmd03.mix" },
        };
        mode_pairs_apply(game_root, "YF", pairs, sizeof pairs / sizeof pairs[0]);
    } else if (!strcmp(id, "ZB49")) {
        static const char *pairs[][2] = {
            { "expandmd02.mix", "zb_Expandmd02.mix" },
            { "expandmd03.mix", "zb_Expandmd03.mix" },
            { "expandmd98.mix", "zb_Expandmd98.mix" },
            { "ecachemd01.mix", "zb_Ecachemd01.mix" },
            { "ecachemd02.mix", "zb_Ecachemd02.mix" },
            { "ecachemd03.mix", "zb_Ecachemd03.mix" },
            { "ecachemd04.mix", "zb_Ecachemd04.mix" },
            { "ecachemd05.mix", "zb_Ecachemd05.mix" },
            { "ecachemd06.mix", "zb_Ecachemd06.mix" },
            { "ecachemd07.mix", "zb_Ecachemd07.mix" },
            { "multimd.mix", "zb_multimd.mix" },
            { "langmd.mix", "zb_langmd.mix" },
            { "language.mix", "zb_language.mix" },
            { "ra2md.csf", "zb_ra2md.csf" },
        };
        mode_pairs_apply(game_root, "ZB49", pairs, sizeof pairs / sizeof pairs[0]);
    }

    /* Stock YR keeps its skirmish country flags in a hard-coded index
     * table (slot 1 -> japi.pcx, slot 7 -> lati.pcx), and does not read the
     * Ares-only File.Flag field.  Where we repurposed those slots for China,
     * install a China flag for the same indexed lookup.  The direct file
     * override takes precedence over any copy left in an older archive. */
    if (!strcmp(id, "ZB49")) {
        char flag_path[PATH_MAX];
        snprintf(flag_path, sizeof flag_path, "%s/zb49_china_flag_43x21.pcx", game_root);
        if (access(flag_path, R_OK) == 0) hle_file_override_set("japi.pcx", flag_path);
    } else if (!strcmp(id, "DDLYGH") || !strcmp(id, "GH") || !strcmp(id, "TR")) {
        /* These mods already had China at [Countries] slot 7 (Cuba's old
         * slot); stock YR still draws Cuba's indexed flag lati.pcx. */
        char flag_path[PATH_MAX];
        snprintf(flag_path, sizeof flag_path, "%s/zb49_china_flag_43x21.pcx", game_root);
        if (access(flag_path, R_OK) == 0) hle_file_override_set("lati.pcx", flag_path);
    }

    /* 尤里的复仇 uses the bundle's base expandmd01 rules as-is; YF ships its
     * own expandmd01 carrying its rules. Everything else gets a merged
     * expandmd01 snapshot. Reunion-based modes layer over the base repack's
     * expandmd01; total conversions use a clean snapshot (or their own
     * Expandmd01) so the repack's HD shell assets don't leak through. */
    /* The bitmap font exists as a loose file in every mod's install; expose
     * the full Chinese font so button labels never render as boxes. */
    {
        char font_path[PATH_MAX];
        snprintf(font_path, sizeof font_path, "%s/game.fnt", game_root);
        if (access(font_path, R_OK) == 0)
            hle_file_override_set("game.fnt", font_path);
    }

    if (strcmp(id, "YR") != 0 && strcmp(id, "YF") != 0) {
        char layer_paths[6][PATH_MAX];
        const char *layers[6];
        int nlayers = 0;
        char cache[PATH_MAX], stamp[PATH_MAX];
        snprintf(cache, sizeof cache, "%s", "");
        snprintf(stamp, sizeof stamp, "%s", "");
        mode_cache_paths(id, cache, sizeof cache, stamp, sizeof stamp);
#define MODE_ADD_LAYER(fname) do { \
            if (nlayers < 6) { \
                char *slot_ = layer_paths[nlayers]; \
                snprintf(slot_, PATH_MAX, "%s/%s", game_root, (fname)); \
                if (access(slot_, R_OK) == 0) { layers[nlayers] = slot_; nlayers++; } \
                else \
                    fprintf(stderr, "[mode] snapshot layer missing: %s\n", slot_); \
            } \
        } while (0)
        char mode_file[64];
        snprintf(mode_file, sizeof mode_file, "mode_%s.mix", id);
        if (!stock_base) {
            /* Reunion-based modes layer the mod rules over the repack's
             * expandmd01 (which carries its UI/palette set). */
            MODE_ADD_LAYER("expandmd01.mix");
            MODE_ADD_LAYER(mode_file);
        } else if (!strcmp(id, "TECH40")) {
            MODE_ADD_LAYER("tech40_Expandmd01.mix");
            MODE_ADD_LAYER(mode_file);
        } else {
            /* Clean snapshot: no repack HD shell assets leak into mods. */
            if (!strcmp(id, "ZB49")) {
                MODE_ADD_LAYER("zb_Expandmd01_plain.mix");
                MODE_ADD_LAYER("zb_ra2md_plain.mix");
            }
            MODE_ADD_LAYER(mode_file);
        }
#undef MODE_ADD_LAYER
        if (nlayers > 0) {
            int ready = mode_merged_ready(layers, nlayers, cache, stamp);
            if (!ready && mode_build_merged_layers(layers, nlayers, cache, id)) {
                mode_write_stamp(layers, nlayers, stamp);
                ready = 1;
                fprintf(stderr, "[mode] built expandmd01 snapshot for %s (%d layers)\n", id, nlayers);
            }
            if (ready && access(cache, R_OK) == 0)
                hle_file_override_set("expandmd01.mix", cache);
            else
                fprintf(stderr, "[mode] failed to build merged mix for %s\n", id);
        }
    }

    fprintf(stderr, "[mode] active version: %s\n", id);
}

/* ---------------------------------------------------------------- touch UI */

static int g_panel_open;
static int g_pressed = -2;       /* -2 none, >=0 row */
void hle_modeswitch_open(void) { g_panel_open = 1; g_pressed = -2; }

static int g_restarting;
static uint32_t g_restart_tick;
static char g_switched_label[64];

/* The main menu is an 800x600 Win32 dialog (resource 0xE2) whose owner-drawn
 * buttons form a column at x=637..799: Single Player 203, Online 247,
 * Network 290, Movies 334, Options 378, Exit 536 (in 800x600 pixels). The
 * version button takes the free slot between Options and Exit, matching the
 * other buttons' size (162x37), and follows the shell's letterboxed rect on
 * non-4:3 screens. */
static float shell_dst(int w, int h, SDL_Rect *d) {
    double br = 800.0 / 600.0, wr = (double)w / (double)h;
    double diff = br > wr ? br - wr : wr - br;
    if (diff < 0.08) {
        d->x = 0; d->y = 0; d->w = w; d->h = h;
    } else if ((long long)w * 600 > (long long)h * 800) {
        d->h = h; d->w = (int)((long long)h * 800 / 600);
        d->x = (w - d->w) / 2; d->y = 0;
    } else {
        d->w = w; d->h = (int)((long long)w * 600 / 800);
        d->x = 0; d->y = (h - d->h) / 2;
    }
    return (float)d->w / 800.0f;
}

static void button_rect(int w, int h, SDL_Rect *r) {
    SDL_Rect d;
    float sc = shell_dst(w, h, &d);
    r->x = d.x + (int)(637.0f * sc + 0.5f);
    r->y = d.y + (int)(458.0f * sc + 0.5f);
    r->w = (int)(162.0f * sc + 0.5f);
    r->h = (int)(37.0f * sc + 0.5f);
}

static void panel_rect(int w, int h, SDL_Rect *r, float *out_scale) {
    SDL_Rect d;
    float sc = shell_dst(w, h, &d);
    if (out_scale) *out_scale = sc;
    r->w = (int)(360.0f * sc);
    r->h = (int)((56 + MODE_COUNT * 46) * sc);
    r->x = d.x + (d.w - r->w) / 2;
    r->y = d.y + (d.h - r->h) / 2;
}

static int row_at(int x, int y, int w, int h) {
    SDL_Rect p;
    float sc;
    panel_rect(w, h, &p, &sc);
    if (x < p.x || x >= p.x + p.w || y < p.y || y >= p.y + p.h) return -1;
    int head = (int)(56.0f * sc);
    int rh = (int)(46.0f * sc);
    if (rh < 1) rh = 1;
    if (y < p.y + head) return -2;
    int row = (y - p.y - head) / rh;
    return row >= 0 && row < MODE_COUNT ? row : -2;
}

int hle_modeswitch_touch_down(int x, int y, int w, int h) {
    if (g_restarting) return 1;
    if (!g_panel_open) return 0;   /* the native menu button handles its own clicks */
    int row = row_at(x, y, w, h);
    if (row >= 0) { g_pressed = row; return 1; }
    /* Tapping outside the panel closes it. */
    g_panel_open = 0;
    g_pressed = -2;
    return 1;
}

void hle_modeswitch_touch_move(int x, int y) {
    (void)x; (void)y;
}

void hle_modeswitch_touch_up(int x, int y, int w, int h) {
    (void)x; (void)y; (void)w; (void)h;
    if (g_restarting) return;
    if (g_panel_open && g_pressed >= 0) {
        int row = g_pressed;
        g_pressed = -2;
        char current[32];
        hle_mode_read(current, sizeof current);
        const char *picked = k_modes[row].id;
        if (!strcmp(picked, current)) {
            g_panel_open = 0;
            return;
        }
        /* Keep what the outgoing mode wrote so the same setup comes back
         * when it is selected again.  mode_settings_activate() restores it. */
        mode_profile_save(current);
        if (mode_write(picked)) {
            snprintf(g_switched_label, sizeof g_switched_label, "%s", k_modes[row].label);
            g_restarting = 1;
            g_restart_tick = hle_ticks_ms();
            g_panel_open = 0;
        }
    }
}

/* ---------------------------------------------------------------- drawing */

static TTF_Font *g_font;
static int g_font_size;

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
    for (int i = 0; font_candidates[i]; i++) {
        if (access(font_candidates[i], R_OK) == 0) {
            g_font = TTF_OpenFont(font_candidates[i], size);
            if (g_font) return;
        }
    }
    const char *p = hle_font_file("MS Sans Serif", 0, 0);
    if (p) g_font = TTF_OpenFont(p, size);
}

static void draw_text(struct SDL_Renderer *ren, const char *text, int x, int y, SDL_Color c) {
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

static void draw_text_center(struct SDL_Renderer *ren, const char *text, int cx, int cy, SDL_Color c) {
    if (!g_font || !text) return;
    int tw = 0, th = 0;
    TTF_SizeUTF8(g_font, text, &tw, &th);
    draw_text(ren, text, cx - tw / 2, cy - th / 2, c);
}

static void draw_text_left(struct SDL_Renderer *ren, const char *text, int x, int cy, SDL_Color c) {
    if (!g_font || !text) return;
    int tw = 0, th = 0;
    TTF_SizeUTF8(g_font, text, &tw, &th);
    draw_text(ren, text, x, cy - th / 2, c);
}

static void draw_border(struct SDL_Renderer *ren, SDL_Rect r, int thickness) {
    for (int i = 0; i < thickness; i++) {
        SDL_Rect o = { r.x + i, r.y + i, r.w - 2 * i, r.h - 2 * i };
        if (o.w <= 0 || o.h <= 0) break;
        SDL_RenderDrawRect(ren, &o);
    }
}

/* Native main-menu buttons are rounded plates: a dark edge, a brushed grey
 * metal bezel, a dark recess, and a red glassy face. The version button
 * copies that recipe so it sits in the column like the game's own buttons. */
static int row_inset(int row, int h, int rad) {
    if (rad <= 0 || row < 0 || row >= h) return 0;
    int d = 0;
    if (row < rad) d = rad - row;
    else if (row >= h - rad) d = row - (h - rad) + 1;
    else return 0;
    if (d > rad) d = rad;
    double v = (double)(rad * rad - d * d);
    if (v < 0) v = 0;
    int inset = rad - (int)(sqrt(v) + 0.5);
    return inset < 0 ? 0 : inset;
}

static void fill_round_rect(struct SDL_Renderer *ren, SDL_Rect r, int rad,
                            Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca) {
    if (r.w <= 0 || r.h <= 0) return;
    if (rad > r.h / 2) rad = r.h / 2;
    if (rad > r.w / 2) rad = r.w / 2;
    SDL_SetRenderDrawColor(ren, cr, cg, cb, ca);
    if (rad <= 0) { SDL_RenderFillRect(ren, &r); return; }
    for (int y = 0; y < rad; y++) {
        int in = row_inset(y, r.h, rad);
        SDL_Rect rr = { r.x + in, r.y + y, r.w - 2 * in, 1 };
        SDL_RenderFillRect(ren, &rr);
    }
    SDL_Rect mid = { r.x, r.y + rad, r.w, r.h - 2 * rad };
    if (mid.h > 0) SDL_RenderFillRect(ren, &mid);
    for (int y = r.h - rad; y < r.h; y++) {
        int in = row_inset(y, r.h, rad);
        SDL_Rect rr = { r.x + in, r.y + y, r.w - 2 * in, 1 };
        SDL_RenderFillRect(ren, &rr);
    }
}

static void fill_round_vgrad(struct SDL_Renderer *ren, SDL_Rect r, int rad,
                             const Uint8 top[3], const Uint8 mid[3], const Uint8 bot[3]) {
    if (r.w <= 0 || r.h <= 0) return;
    if (rad > r.h / 2) rad = r.h / 2;
    if (rad > r.w / 2) rad = r.w / 2;
    for (int y = 0; y < r.h; y++) {
        float t = r.h > 1 ? (float)y / (float)(r.h - 1) : 0.5f;
        Uint8 c[3];
        if (t < 0.5f) {
            float u = t / 0.5f;
            for (int k = 0; k < 3; k++) c[k] = (Uint8)(top[k] + (mid[k] - top[k]) * u);
        } else {
            float u = (t - 0.5f) / 0.5f;
            for (int k = 0; k < 3; k++) c[k] = (Uint8)(mid[k] + (bot[k] - mid[k]) * u);
        }
        int in = row_inset(y, r.h, rad);
        SDL_Rect rr = { r.x + in, r.y + y, r.w - 2 * in, 1 };
        SDL_SetRenderDrawColor(ren, c[0], c[1], c[2], 255);
        SDL_RenderFillRect(ren, &rr);
    }
}

static void fill_red_plate(struct SDL_Renderer *ren, SDL_Rect r, int rad) {
    if (r.w <= 0 || r.h <= 0) return;
    if (rad > r.h / 2) rad = r.h / 2;
    if (rad > r.w / 2) rad = r.w / 2;
    for (int y = 0; y < r.h; y++) {
        float t = r.h > 1 ? (float)y / (float)(r.h - 1) : 0.5f;
        int cr, cg, cb;
        if (t < 0.42f) {
            float u = t / 0.42f;
            cr = (int)(55 + (215 - 55) * u);
            cg = (int)(12 + (8 - 12) * u);
            cb = (int)(10 + (8 - 10) * u);
        } else if (t < 0.60f) {
            cr = 210; cg = 8; cb = 8;
        } else {
            float u = (t - 0.60f) / 0.40f;
            cr = (int)(205 + (48 - 205) * u);
            cg = (int)(8 + (12 - 8) * u);
            cb = (int)(8 + (10 - 8) * u);
        }
        int in = row_inset(y, r.h, rad);
        SDL_Rect rr = { r.x + in, r.y + y, r.w - 2 * in, 1 };
        SDL_SetRenderDrawColor(ren, (Uint8)cr, (Uint8)cg, (Uint8)cb, 255);
        SDL_RenderFillRect(ren, &rr);
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    int sw = (int)(r.w * 0.16f);
    if (sw < 2) sw = 2;
    if (sw > r.w / 2) sw = r.w / 2;
    for (int i = 0; i < sw; i++) {
        float u = 1.0f - (float)i / (float)sw;
        Uint8 a = (Uint8)(135.0f * u * u);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, a);
        SDL_Rect le = { r.x + i, r.y, 1, r.h };
        SDL_Rect ri = { r.x + r.w - 1 - i, r.y, 1, r.h };
        SDL_RenderFillRect(ren, &le);
        SDL_RenderFillRect(ren, &ri);
    }
    for (int i = 0; i < 2; i++) {
        int a = i == 0 ? 95 : 45;
        SDL_SetRenderDrawColor(ren, 0, 0, 0, (Uint8)a);
        int it = row_inset(i, r.h, rad);
        SDL_Rect rt = { r.x + it, r.y + i, r.w - 2 * it, 1 };
        SDL_RenderFillRect(ren, &rt);
        int yb = r.h - 1 - i;
        int ib = row_inset(yb, r.h, rad);
        SDL_Rect rb = { r.x + ib, r.y + yb, r.w - 2 * ib, 1 };
        SDL_RenderFillRect(ren, &rb);
    }
}

static void draw_native_button(struct SDL_Renderer *ren, SDL_Rect b, float sc) {
    int rad = (int)(5.0f * sc + 0.5f);
    if (rad < 2) rad = 2;
    if (rad > b.h / 2) rad = b.h / 2;
    int edge = (int)(1.0f * sc + 0.5f);
    if (edge < 1) edge = 1;
    int frame = (int)(3.0f * sc + 0.5f);
    if (frame < 2) frame = 2;
    int recess = (int)(1.0f * sc + 0.5f);
    if (recess < 1) recess = 1;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    fill_round_rect(ren, b, rad, 28, 22, 18, 255);
    SDL_Rect r1 = { b.x + edge, b.y + edge, b.w - 2 * edge, b.h - 2 * edge };
    if (r1.w > 0 && r1.h > 0) {
        const Uint8 top[3] = { 178, 176, 166 };
        const Uint8 mid[3] = { 120, 118, 112 };
        const Uint8 bot[3] = { 52, 44, 40 };
        fill_round_vgrad(ren, r1, rad - edge, top, mid, bot);
    }
    SDL_Rect r2 = { r1.x + frame, r1.y + frame, r1.w - 2 * frame, r1.h - 2 * frame };
    if (r2.w > 0 && r2.h > 0) {
        fill_round_rect(ren, r2, rad - edge - frame, 24, 10, 10, 255);
        SDL_Rect r3 = { r2.x + recess, r2.y + recess, r2.w - 2 * recess, r2.h - 2 * recess };
        if (r3.w > 0 && r3.h > 0) {
            int rad3 = rad - edge - frame - recess;
            if (rad3 < 0) rad3 = 0;
            fill_red_plate(ren, r3, rad3);
        }
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

static void draw_gold_text_center(struct SDL_Renderer *ren, const char *text,
                                  int cx, int cy, float sc) {
    if (!g_font || !text) return;
    int tw = 0, th = 0;
    TTF_SizeUTF8(g_font, text, &tw, &th);
    int ox = cx - tw / 2, oy = cy - th / 2;
    int ow = (int)(1.3f * sc + 0.5f);
    if (ow < 2) ow = 2;
    SDL_Color dark = { 40, 6, 6, 255 };
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (dx || dy) draw_text(ren, text, ox + dx * ow, oy + dy * ow, dark);
    draw_text(ren, text, ox, oy + ow, dark);
    draw_text(ren, text, ox, oy, (SDL_Color){ 255, 214, 92, 255 });
}

void hle_modeswitch_draw(struct SDL_Renderer *ren, int w, int h) {
    if (!ren) return;
    SDL_Rect d;
    float sc = shell_dst(w, h, &d);
    int fs = (int)(20.0f * sc + 0.5f);
    if (fs < 12) fs = 12;
    ensure_font(fs);
    if (!g_font) return;
    if (g_restarting) {
        SDL_Rect p;
        float psc;
        panel_rect(w, h, &p, &psc);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 10, 16, 26, 235);
        SDL_RenderFillRect(ren, &p);
        SDL_SetRenderDrawColor(ren, 210, 180, 90, 235);
        int pline = (int)(2.0f * psc + 0.5f);
        if (pline < 1) pline = 1;
        draw_border(ren, p, pline);
        char msg[128];
        snprintf(msg, sizeof msg, "已切换为：%s", g_switched_label);
        draw_text_center(ren, msg, p.x + p.w / 2, p.y + p.h / 2 - (int)(24.0f * psc),
                         (SDL_Color){ 255, 228, 150, 255 });
        draw_text_center(ren, "正在退出，请重新打开游戏", p.x + p.w / 2, p.y + p.h / 2 + (int)(24.0f * psc),
                         (SDL_Color){ 235, 238, 242, 255 });
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        if (hle_ticks_ms() - g_restart_tick > 1500) exit(0);
        return;
    }

    if (!g_panel_open) return;   /* native menu button is drawn by the game */

    SDL_Rect p;
    float psc;
    panel_rect(w, h, &p, &psc);
    int line = (int)(2.0f * psc + 0.5f);
    if (line < 1) line = 1;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 14, 22, 34, 232);
    SDL_RenderFillRect(ren, &p);
    SDL_SetRenderDrawColor(ren, 210, 180, 90, 235);
    draw_border(ren, p, line);

    int head = (int)(56.0f * psc);
    int rh = (int)(46.0f * psc);
    int pad = (int)(6.0f * psc);
    int hlh = (int)(40.0f * psc);
    int lx = (int)(28.0f * psc);
    int rx = (int)(20.0f * psc);
    draw_text_center(ren, "选择游戏版本", p.x + p.w / 2, p.y + head / 2,
                     (SDL_Color){ 255, 228, 150, 255 });

    char current[32];
    hle_mode_read(current, sizeof current);
    for (int row = 0; row < MODE_COUNT; row++) {
        int cy = p.y + head + row * rh + rh / 2;
        int on = !strcmp(k_modes[row].id, current);
        int pressed = g_pressed == row;
        if (on || pressed) {
            SDL_Rect hl = { p.x + pad, cy - hlh / 2, p.w - 2 * pad, hlh };
            SDL_SetRenderDrawColor(ren, on ? 28 : 40, on ? 80 : 70, on ? 130 : 110, pressed ? 230 : 170);
            SDL_RenderFillRect(ren, &hl);
        }
        draw_text_left(ren, k_modes[row].label, p.x + lx, cy, (SDL_Color){ 235, 238, 242, 255 });
        if (on) {
            const char *mark = "当前";
            int mw = 0, mh = 0;
            TTF_SizeUTF8(g_font, mark, &mw, &mh);
            draw_text(ren, mark, p.x + p.w - mw - rx, cy - mh / 2,
                      (SDL_Color){ 255, 214, 80, 255 });
        }
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

/* Restrict loader compatibility fixes to Mental Omega. */
int hle_mo_mode_active(void) {
    char mode[32];
    hle_mode_read(mode, sizeof mode);
    return !strcmp(mode,"MO");
}

int hle_ddlygh_extra_country(void) {
    char mode[32];
    hle_mode_read(mode, sizeof mode);
    return !strcmp(mode,"DDLYGH");
}
