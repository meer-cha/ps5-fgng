/* versions_test.c - host test of one game at several versions and under several titles, with the real profiles and
 * patch tables (games/gta6/<version>): each profile's titles, its own patch table, and the players' XML entries judged
 * for the version that runs (loader/patch.c xml_for), the PS Patch System's file read for every title.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The version itself is picked in loader/inject.c (version_of: the profile whose register import has its shape in the
 * game's code), which builds only with the PS5 SDK; here each launch is given the profile it would pick. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../common/ng_switch.h"
#include "../../loader/patch.h"

static int fails;
#define EXPECT(cond) \
    do { \
        if (!(cond)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            fails++; \
        } \
    } while (0)

extern const struct ng_game *const ng_games[];
extern const unsigned ng_game_count;
extern const struct ng_game ng_game_gta6, ng_game_gta6_01_003_001;
extern const struct ng_patch_set ng_patch_set_gta6, ng_patch_set_gta6_01_003_001;

/* --- a stand-in game: zero, as large as the larger program; the patches find no stock bytes, the XML entries are
 * only judged (the PS Patch System's are listed at xml_patches 1, never applied) --- */
#define GAME_BASE 0x800000000ull
static uint8_t *mem;
static uint32_t mem_bytes;

static int rd(pid_t pid, uint64_t at, void *buf, size_t n)
{
    (void)pid;
    if (at < GAME_BASE || at - GAME_BASE + n > mem_bytes)
        return -1;
    memcpy(buf, mem + (at - GAME_BASE), n);
    return 0;
}

static int wr(pid_t pid, uint64_t at, const void *buf, size_t n)
{
    (void)pid;
    if (at < GAME_BASE || at - GAME_BASE + n > mem_bytes)
        return -1;
    memcpy(mem + (at - GAME_BASE), buf, n);
    return 0;
}

static const struct ng_patch_io io = { 1, GAME_BASE, rd, wr };

static void put_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* an entry's state as ng_patch_xml_result gives it (0 not usable, 1 off, ...), -1 not listed; *why its reason */
static int xml_state(const char *name, const char **why)
{
    const char *nm, *w;
    for (int k = 0; ng_patch_xml_result(k, &nm, &w) >= 0; k++)
        if (!strcmp(nm, name)) {
            if (why)
                *why = w;
            return ng_patch_xml_result(k, NULL, NULL);
        }
    return -1;
}

/* the profiles: titles, versions, and each its own patch table */
static void profiles(void)
{
    EXPECT(ng_game_has_title(&ng_game_gta6, "PPSA38500") && !ng_game_has_title(&ng_game_gta6, "PPSA01547"));
    EXPECT(ng_game_has_title(&ng_game_gta6_01_003_001, "PPSA01547") && ng_game_has_title(&ng_game_gta6_01_003_001, "PPSA38500"));
    EXPECT(!ng_game_has_title(&ng_game_gta6_01_003_001, "PPSA3850") && !ng_game_has_title(&ng_game_gta6_01_003_001, "PPSA385000"));
    EXPECT(!strcmp(ng_game_gta6.version, "01.002.001") && !strcmp(ng_game_gta6_01_003_001.version, "01.003.001"));
    EXPECT(ng_patch_set_gta6.game == &ng_game_gta6 && ng_patch_set_gta6_01_003_001.game == &ng_game_gta6_01_003_001);
    /* no two profiles with a title in common at the same version, and their register imports apart: the loader tells
     * the versions of one title by that import's place */
    for (unsigned a = 0; a < ng_game_count; a++)
        for (unsigned b = a + 1; b < ng_game_count; b++)
            for (unsigned k = 0; k < NG_GAME_TITLES && ng_games[a]->title_ids[k]; k++)
                if (ng_game_has_title(ng_games[b], ng_games[a]->title_ids[k])) {
                    EXPECT(strcmp(ng_games[a]->version, ng_games[b]->version) != 0);
                    EXPECT(ng_games[a]->register_stub != ng_games[b]->register_stub);
                }
}

#define LINE(addr, value) "<Line Type=\"bytes\" Address=\"" addr "\" Value=\"" value "\"/>"
#define ENTRY(name, ver, lines) \
    "<Metadata Title=\"t\" Name=\"" name "\" AppVer=\"" ver "\" AppElf=\"eboot.bin\"><PatchList>" lines "</PatchList></Metadata>\n"

/* PPSA38500's PS Patch System file with entries for both versions, judged for the version that runs */
static void xml_versions(const char *dir)
{
    char sys[560], pattern[600], other[600], logf[600];
    snprintf(sys, sizeof sys, "%s/xml_prospero", dir);
    mkdir(dir, 0777);
    mkdir(sys, 0777);
    snprintf(pattern, sizeof pattern, "%s/%%s.xml", sys);
    snprintf(logf, sizeof logf, "%s/patches.txt", dir);
    char path[640];
    snprintf(path, sizeof path, "%s/PPSA38500.xml", sys);
    put_file(path, "<?xml version=\"1.0\"?>\n<Patch>\n<TitleID><ID>PPSA38500</ID></TitleID>\n"
                   ENTRY("for 01.002.001", "01.002.001", LINE("0x00500000", "11"))
                   ENTRY("for 01.003.001", "01.003.001", LINE("0x00500100", "22"))
                   /* one patch for both versions (the same lines: one id), listed once for each: the copy for the version
                    * that runs counts */
                   ENTRY("both", "01.002.001", LINE("0x00500200", "33"))
                   ENTRY("both", "01.003.001", LINE("0x00500200", "33"))
                   "</Patch>\n");
    snprintf(other, sizeof other, "%s/PPSA01547.xml", sys);
    put_file(other, "<?xml version=\"1.0\"?>\n<Patch>\n<TitleID><ID>PPSA01547</ID></TitleID>\n"
                    ENTRY("PPSA01547's", "01.003.001", LINE("0x00500400", "55")) "</Patch>\n");

    struct ng_cfg cfg;
    ng_cfg_defaults(&cfg);
    cfg.xml_patches = 1; /* the PS Patch System's entries: listed, not applied */
    const char *why = "";

    /* 01.003.001 (PPSA38500 or PPSA01547: one profile) */
    ng_patch_prepare(&cfg, NULL, pattern, logf, NULL);
    ng_patch_launch(&ng_game_gta6_01_003_001, &io, 16ll << 30, 0, ng_game_gta6_01_003_001.pad_lo, 1164);
    EXPECT(xml_state("for 01.003.001", &why) == 1);
    EXPECT(xml_state("for 01.002.001", &why) == 0 && strstr(why, "made for version 01.002.001, not 01.003.001"));
    EXPECT(xml_state("both", &why) == 1);
    EXPECT(xml_state("PPSA01547's", &why) == 1); /* both titles' files are read */

    /* 01.002.001: PPSA38500 only */
    ng_patch_prepare(&cfg, NULL, pattern, logf, NULL);
    ng_patch_launch(&ng_game_gta6, &io, 16ll << 30, 0, ng_game_gta6.pad_lo, 1164);
    EXPECT(xml_state("for 01.002.001", &why) == 1);
    EXPECT(xml_state("for 01.003.001", &why) == 0 && strstr(why, "made for version 01.003.001, not 01.002.001"));
    EXPECT(xml_state("both", &why) == 1);
    EXPECT(xml_state("PPSA01547's", &why) == -1); /* another title's file: not listed once the version is known */

    /* the inputs stamp follows every title's file */
    ng_patch_prepare(&cfg, NULL, pattern, logf, NULL);
    EXPECT(!ng_patch_inputs_changed());
    put_file(other, "<?xml version=\"1.0\"?>\n<Patch>\n<TitleID><ID>PPSA01547</ID></TitleID>\n"
                    ENTRY("PPSA01547's", "01.003.001", LINE("0x00500400", "5566")) "</Patch>\n");
    EXPECT(ng_patch_inputs_changed());
    unlink(path);
    unlink(other);
    unlink(logf);
    rmdir(sys);
}

#if defined(__x86_64__)
/* Run 01.003.001's ultrawide 21:9 and 32:9 code caves in an execute-only (PROT_EXEC) page against a stand-in image,
 * proving XOM safety and verifying all 5 cave routines (Perspective, Camera, GetWidth, GetSize, SetViewport). */
#define UW_BASE       0x200000000ull
#define UW_CAVE       0x08ecbd00u
#define UW_PERSP      0x0173a35cu
#define UW_CAM        0x0097c05cu
#define UW_GETW       0x017444d0u
#define UW_HWVP_CALL  0x017442aau
#define UW_HWVP_RET   0x017442b0u
#define UW_GETSZ      0x003dc020u
#define UW_SETVP      0x0227ff80u
#define UW_ASPECT_VAR 0x0e6d8238u
#define UW_UI_W       0x0cc69a00u
#define UW_UI_H       0x0cc69a04u

struct sf_viewport {
    int32_t buf_w, buf_h, left, top, w, h;
    int32_t sc_left, sc_top, sc_w, sc_h;
    uint32_t flags;
    float scale, aspect;
};

static uint8_t *uw_page(uint32_t off)
{
    void *const at = (void *)(uintptr_t)((UW_BASE + off) & ~0xfffull);
    void *p = mmap(at, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    return p == at ? (uint8_t *)p : NULL;
}

static uint32_t f2u(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

static struct sf_viewport setvp_got;
static uint64_t setvp_got_rdi;
static int setvp_calls;

static void setvp_sink(uint64_t rdi, const struct sf_viewport *vp)
{
    setvp_got_rdi = rdi;
    setvp_got = *vp;
    setvp_calls++;
}

static float run_persp(float aspect)
{
    static uint8_t vp_obj[0x800];
    memset(vp_obj, 0, sizeof vp_obj);
    uint32_t in_bits = f2u(aspect);
    uint64_t entry = UW_BASE + UW_PERSP;
    __asm__ volatile(
        "mov %[obj], %%rbx\n\t"
        "vmovd %[bits], %%xmm1\n\t"
        "call *%[fn]\n\t"
        :
        : [obj] "r"(vp_obj), [bits] "r"(in_bits), [fn] "r"(entry)
        : "rax", "rbx", "xmm1", "cc", "memory");
    float out;
    memcpy(&out, vp_obj + 0x6dc, 4);
    return out;
}

static float run_cam(void)
{
    uint32_t out_bits = 0;
    uint64_t entry = UW_BASE + UW_CAM;
    __asm__ volatile(
        "call *%[fn]\n\t"
        "vmovd %%xmm1, %[bits]\n\t"
        : [bits] "=r"(out_bits)
        : [fn] "r"(entry)
        : "rax", "xmm1", "cc", "memory");
    float out;
    memcpy(&out, &out_bits, 4);
    return out;
}

static void ultrawide_01_003_001_exec(const struct ng_patch_def *def, float want_aspect, uint32_t num48, float want_pa)
{
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx"))
        return;
    uint8_t *p_cave = uw_page(UW_CAVE), *p_persp = uw_page(UW_PERSP), *p_cam = uw_page(UW_CAM),
            *p_getw = uw_page(UW_GETW), *p_getsz = uw_page(UW_GETSZ), *p_setvp = uw_page(UW_SETVP),
            *p_asp = uw_page(UW_ASPECT_VAR), *p_ui = uw_page(UW_UI_W);
    /* note: UW_GETW (0x17444d0) and UW_HWVP_CALL (0x17442aa) are on the SAME 4 KiB page 0x1744000 */
    EXPECT(p_cave && p_persp && p_cam && p_getw && p_getsz && p_setvp && p_asp && p_ui);
    if (!p_cave || !p_persp || !p_cam || !p_getw || !p_getsz || !p_setvp || !p_asp || !p_ui)
        return;

    /* install cave and hooks */
    memcpy(p_cave + (UW_CAVE & 0xfffu), def->line[0].now, def->line[0].bytes);
    memcpy(p_persp + (UW_PERSP & 0xfffu), def->line[1].now, def->line[1].bytes);
    p_persp[(UW_PERSP + 8) & 0xfffu] = 0xc3; /* ret at G_PERSP_RET */
    memcpy(p_cam + (UW_CAM & 0xfffu), def->line[2].now, def->line[2].bytes);
    p_cam[(UW_CAM + 8) & 0xfffu] = 0xc3; /* ret at G_CAM_RET */
    memcpy(p_getw + (UW_GETW & 0xfffu), def->line[3].now, def->line[3].bytes);
    /* stub at UW_HWVP_CALL: `call UW_GETW (5B); ret (1B)` -> return address on stack is UW_HWVP_CALL + 5 = 0x17442af?
     * Place `nop (1B)` at 0x17442aa, `call UW_GETW (5B)` at 0x17442ab..0x17442af -> return addr is EXACTLY 0x17442b0! */
    p_getw[0x2aa] = 0x90;
    p_getw[0x2ab] = 0xe8;
    const int32_t rel_getw = (int32_t)(UW_GETW - UW_HWVP_RET);
    memcpy(p_getw + 0x2ac, &rel_getw, 4);
    p_getw[0x2b0] = 0xc3; /* ret at UW_HWVP_RET */
    memcpy(p_getsz + (UW_GETSZ & 0xfffu), def->line[4].now, def->line[4].bytes);
    memcpy(p_setvp + (UW_SETVP & 0xfffu), def->line[9].now, def->line[9].bytes);
    /* stub at UW_SETVP + 9 (G_SETVP_RET): movabs rax, setvp_sink; jmp rax */
    uint8_t *sret = p_setvp + ((UW_SETVP + 9) & 0xfffu);
    sret[0] = 0x48, sret[1] = 0xb8;
    const uint64_t sink = (uint64_t)(uintptr_t)setvp_sink;
    memcpy(sret + 2, &sink, 8);
    sret[10] = 0xff, sret[11] = 0xe0;

    /* mark ALL code pages execute-only (XOM!) */
    EXPECT(mprotect(p_cave, 4096, PROT_EXEC) == 0);
    EXPECT(mprotect(p_persp, 4096, PROT_EXEC) == 0);
    EXPECT(mprotect(p_cam, 4096, PROT_EXEC) == 0);
    EXPECT(mprotect(p_getw, 4096, PROT_EXEC) == 0);
    EXPECT(mprotect(p_getsz, 4096, PROT_EXEC) == 0);
    EXPECT(mprotect(p_setvp, 4096, PROT_EXEC) == 0);

    /* 1. grcViewport::Perspective: 16:9 -> ultrawide, 1.0 & 4:3 untouched */
    EXPECT(f2u(run_persp(16.0f / 9.0f)) == f2u(want_aspect));
    EXPECT(f2u(run_persp(1.0f)) == f2u(1.0f));
    EXPECT(f2u(run_persp(4.0f / 3.0f)) == f2u(4.0f / 3.0f));

    /* 2. camera aspect read [0x0e6d8238] */
    const uint32_t a169 = f2u(16.0f / 9.0f), a10 = f2u(1.0f);
    memcpy(p_asp + (UW_ASPECT_VAR & 0xfffu), &a169, 4);
    EXPECT(f2u(run_cam()) == f2u(want_aspect));
    memcpy(p_asp + (UW_ASPECT_VAR & 0xfffu), &a10, 4);
    EXPECT(f2u(run_cam()) == a10);

    /* 3 & 4. GetWidth & GetSize across 4K, 1440p, 1080p, plus GPU hardware viewport caller keeping physical width */
    typedef uint32_t (*getw_fn)(void *);
    typedef void (*getsz_fn)(void *, int32_t *, int32_t *);
    const getw_fn fn_getw = (getw_fn)(uintptr_t)(UW_BASE + UW_GETW);
    const getw_fn fn_hwvp = (getw_fn)(uintptr_t)(UW_BASE + UW_HWVP_CALL);
    const getsz_fn fn_getsz = (getsz_fn)(uintptr_t)(UW_BASE + UW_GETSZ);
    const int32_t res[3][2] = { { 3840, 2160 }, { 2560, 1440 }, { 1920, 1080 } };
    for (int i = 0; i < 3; i++) {
        memcpy(p_ui + (UW_UI_W & 0xfffu), &res[i][0], 4);
        memcpy(p_ui + (UW_UI_H & 0xfffu), &res[i][1], 4);
        const int32_t log_w = (res[i][0] * (int32_t)num48) / 48;
        EXPECT(fn_getw(NULL) == (uint32_t)log_w);
        EXPECT(fn_hwvp(NULL) == (uint32_t)res[i][0]); /* GPU hardware viewport keeps physical width! */
        int32_t gw = 0, gh = 0;
        fn_getsz(NULL, &gw, &gh);
        EXPECT(gw == log_w && gh == res[i][1]);
    }

    /* 5. MovieImpl::SetViewport at 4K */
    memcpy(p_ui + (UW_UI_W & 0xfffu), &res[0][0], 4);
    memcpy(p_ui + (UW_UI_H & 0xfffu), &res[0][1], 4);
    const int32_t log4k = (3840 * (int32_t)num48) / 48;
    typedef void (*setvp_fn)(uint64_t, const struct sf_viewport *);
    const setvp_fn fn_setvp = (setvp_fn)(uintptr_t)(UW_BASE + UW_SETVP);

    /* Path 1a: full-screen logical viewport */
    const struct sf_viewport vp_full = { log4k, 2160, 0, 0, log4k, 2160, 0, 0, 0, 0, 0, 1.0f, 1.0f };
    struct sf_viewport vp_copy = vp_full;
    setvp_calls = 0;
    fn_setvp(0x12345678ull, &vp_copy);
    EXPECT(setvp_calls == 1 && setvp_got_rdi == 0x12345678ull);
    EXPECT(!memcmp(&vp_copy, &vp_full, sizeof vp_full)); /* const input untouched! */
    EXPECT(setvp_got.buf_w == 3840 && setvp_got.buf_h == 2160 && setvp_got.left == 0 && setvp_got.w == 3840 &&
           setvp_got.h == 2160 && f2u(setvp_got.aspect) == f2u(want_pa));

    /* Path 1b: right-anchored sub-viewport with scissor */
    const int32_t sub_l = log4k - 520, sub_w = 400;
    const struct sf_viewport vp_sub = { log4k, 2160, sub_l, 100, sub_w, 200, sub_l - 20, 80, sub_w + 40, 240, 7, 1.0f, 1.0f };
    vp_copy = vp_sub;
    fn_setvp(0xabcdef01ull, &vp_copy);
    EXPECT(!memcmp(&vp_copy, &vp_sub, sizeof vp_sub));
    EXPECT(setvp_got.buf_w == 3840 && setvp_got.buf_h == 2160 && setvp_got.top == 100 && setvp_got.h == 200 &&
           setvp_got.flags == 7 && f2u(setvp_got.aspect) == f2u(want_pa));
    if (num48 == 63)
        EXPECT(setvp_got.left == 3444 && setvp_got.w == 305 && setvp_got.sc_left == 3429 && setvp_got.sc_w == 335);
    else if (num48 == 64)
        EXPECT(setvp_got.left == 3450 && setvp_got.w == 300 && setvp_got.sc_left == 3435 && setvp_got.sc_w == 330);
    else
        EXPECT(setvp_got.left == 3580 && setvp_got.w == 200 && setvp_got.sc_left == 3570 && setvp_got.sc_w == 220);

    /* Path 2: re-entrant SetViewScaleMode with already-converted Viewport -> NO double scaling! */
    struct sf_viewport vp_re = setvp_got;
    fn_setvp(0x11112222ull, &vp_re);
    EXPECT(!memcmp(&setvp_got, &vp_re, sizeof vp_re));

    /* Path 3: direct physical 3840x2160 screen viewport with AspectRatio == 1.0f -> sets AspectRatio only */
    const struct sf_viewport vp_phys = { 3840, 2160, 0, 0, 3840, 2160, 0, 0, 0, 0, 0, 1.0f, 1.0f };
    fn_setvp(0x33334444ull, &vp_phys);
    EXPECT(setvp_got.buf_w == 3840 && setvp_got.left == 0 && setvp_got.w == 3840 && f2u(setvp_got.aspect) == f2u(want_pa));

    /* In-world render target (car dashboard 512x512): completely untouched! */
    const struct sf_viewport vp_dash = { 512, 512, 0, 0, 512, 512, 0, 0, 0, 0, 0, 1.0f, 1.0f };
    fn_setvp(0x55556666ull, &vp_dash);
    EXPECT(!memcmp(&setvp_got, &vp_dash, sizeof vp_dash));

    munmap(p_cave, 4096), munmap(p_persp, 4096), munmap(p_cam, 4096), munmap(p_getw, 4096);
    munmap(p_getsz, 4096), munmap(p_setvp, 4096), munmap(p_asp, 4096), munmap(p_ui, 4096);
}
#endif

static void ultrawide_01_003_001(void)
{
    const struct ng_patch_set *s = &ng_patch_set_gta6_01_003_001;
    const struct ng_game *g = &ng_game_gta6_01_003_001;
    EXPECT(s->opt_count == 3 && s->sw_count == 3);
    const int i21 = ng_patch_find(s, "vi-ultrawide-21-9");
    const int i32 = ng_patch_find(s, "vi-ultrawide-32-9");
    const int i5k = ng_patch_find(s, "vi-ultrawide-5k2k");
    EXPECT(i21 == (int)s->count && i32 == (int)s->count + 1 && i5k == (int)s->count + 2);
    const struct ng_patch_def *d21 = &s->opt[0], *d32 = &s->opt[1], *d5k = &s->opt[2];
    EXPECT(d21->group == 7 && d32->group == 7 && d5k->group == 7 &&
           d21->lines == 10 && d32->lines == 10 && d5k->lines == 10);

    /* verify zero overlap with every built-in patch, keep[], blocked[], print[], and game.c hooks */
    for (unsigned k = 0; k < 3; k++) {
        const struct ng_patch_def *d = &s->opt[k];
        for (unsigned j = 0; j < d->lines; j++) {
            const struct ng_patch_line *l = &d->line[j];
            EXPECT(l->at + l->bytes <= g->image_end && memcmp(l->was, l->now, l->bytes) != 0);
            for (unsigned p = 0; p < s->count; p++)
                for (unsigned q = 0; q < s->patch[p].lines; q++) {
                    const struct ng_patch_line *o = &s->patch[p].line[q];
                    EXPECT(!(l->at < o->at + o->bytes && o->at < l->at + l->bytes));
                }
            for (unsigned p = 0; p < s->keep_count; p++)
                EXPECT(!(l->at < s->keep[p].at + s->keep[p].bytes && s->keep[p].at < l->at + l->bytes));
            for (unsigned p = 0; p < s->blocked_count; p++)
                EXPECT(!(l->at <= s->blocked[p] && s->blocked[p] < l->at + l->bytes));
            for (unsigned p = 0; p < s->print_count; p++)
                EXPECT(!(l->at < s->print[p].at + s->print[p].bytes && s->print[p].at < l->at + l->bytes));
        }
    }

    /* populate stand-in memory with 01.003.001 stock bytes and test vi_ultrawide=1, =2, =3, and fov conflict */
    memset(mem, 0, mem_bytes);
    for (unsigned p = 0; p < s->count; p++) {
        if (!strcmp(s->patch[p].id, "pssr-on"))
            continue;
        for (unsigned q = 0; q < s->patch[p].lines; q++)
            memcpy(mem + s->patch[p].line[q].at, s->patch[p].line[q].was, s->patch[p].line[q].bytes);
    }
    for (unsigned q = 0; q < d21->lines; q++)
        memcpy(mem + d21->line[q].at, d21->line[q].was, d21->line[q].bytes);

    struct ng_cfg cfg;
    ng_cfg_defaults(&cfg);
    cfg.vi_ultrawide = 1;
    ng_patch_prepare(&cfg, NULL, NULL, NULL, NULL);
    ng_patch_launch(g, &io, 16ll << 30, 0, g->pad_lo, 1164);
    EXPECT(ng_patch_result(i21, NULL) == 1 && ng_patch_result(i32, NULL) == 0 && ng_patch_result(i5k, NULL) == 0);
    for (unsigned q = 0; q < d21->lines; q++)
        EXPECT(!memcmp(mem + d21->line[q].at, d21->line[q].now, d21->line[q].bytes));
    /* live FOV change while ultrawide is in must wait for next start */
    char said[256] = "";
    cfg.fov = 120;
    EXPECT(ng_patch_live(&cfg, said, sizeof said) == 0 && strstr(said, "not while vi-ultrawide-21-9 is in") != NULL);

    /* at launch with both fov and vi_ultrawide set: fov wins */
    for (unsigned q = 0; q < d21->lines; q++)
        memcpy(mem + d21->line[q].at, d21->line[q].was, d21->line[q].bytes);
    ng_patch_prepare(&cfg, NULL, NULL, NULL, NULL);
    ng_patch_launch(g, &io, 16ll << 30, 0, g->pad_lo, 1164);
    const int ifov120 = ng_patch_find(s, "fov-120");
    EXPECT(ng_patch_result(ifov120, NULL) == 1 && ng_patch_result(i21, NULL) == 3);
    for (unsigned q = 0; q < s->patch[ifov120].lines; q++)
        memcpy(mem + s->patch[ifov120].line[q].at, s->patch[ifov120].line[q].was, s->patch[ifov120].line[q].bytes);

    /* vi_ultrawide = 2 applies 32:9 */
    for (unsigned q = 0; q < d32->lines; q++)
        memcpy(mem + d32->line[q].at, d32->line[q].was, d32->line[q].bytes);
    ng_cfg_defaults(&cfg);
    cfg.vi_ultrawide = 2;
    ng_patch_prepare(&cfg, NULL, NULL, NULL, NULL);
    ng_patch_launch(g, &io, 16ll << 30, 0, g->pad_lo, 1164);
    EXPECT(ng_patch_result(i32, NULL) == 1 && ng_patch_result(i21, NULL) == 0 && ng_patch_result(i5k, NULL) == 0);
    for (unsigned q = 0; q < d32->lines; q++)
        EXPECT(!memcmp(mem + d32->line[q].at, d32->line[q].now, d32->line[q].bytes));

    /* vi_ultrawide = 3 applies 5K2K (64:27) and also blocks live fov and yields to launch fov */
    for (unsigned q = 0; q < d5k->lines; q++)
        memcpy(mem + d5k->line[q].at, d5k->line[q].was, d5k->line[q].bytes);
    ng_cfg_defaults(&cfg);
    cfg.vi_ultrawide = 3;
    ng_patch_prepare(&cfg, NULL, NULL, NULL, NULL);
    ng_patch_launch(g, &io, 16ll << 30, 0, g->pad_lo, 1164);
    EXPECT(ng_patch_result(i5k, NULL) == 1 && ng_patch_result(i21, NULL) == 0 && ng_patch_result(i32, NULL) == 0);
    for (unsigned q = 0; q < d5k->lines; q++)
        EXPECT(!memcmp(mem + d5k->line[q].at, d5k->line[q].now, d5k->line[q].bytes));
    said[0] = 0;
    cfg.fov = 130;
    EXPECT(ng_patch_live(&cfg, said, sizeof said) == 0 && strstr(said, "not while vi-ultrawide-5k2k is in") != NULL);
    for (unsigned q = 0; q < d5k->lines; q++)
        memcpy(mem + d5k->line[q].at, d5k->line[q].was, d5k->line[q].bytes);
    ng_patch_prepare(&cfg, NULL, NULL, NULL, NULL);
    ng_patch_launch(g, &io, 16ll << 30, 0, g->pad_lo, 1164);
    EXPECT(ng_patch_result(ng_patch_find(s, "fov-130"), NULL) == 1 && ng_patch_result(i5k, NULL) == 3);

#if defined(__x86_64__)
    ultrawide_01_003_001_exec(d21, 21.0f / 9.0f, 63u, 21.0f / 16.0f);
    ultrawide_01_003_001_exec(d32, 32.0f / 9.0f, 96u, 32.0f / 16.0f);
    ultrawide_01_003_001_exec(d5k, 64.0f / 27.0f, 64u, 4.0f / 3.0f);
#endif
}

int main(int argc, char **argv)
{
    char dir[512];
    snprintf(dir, sizeof dir, "%s", argc > 1 ? argv[1] : "/tmp/ng_versions_test");
    for (unsigned g = 0; g < ng_game_count; g++)
        if (ng_games[g]->image_end > mem_bytes)
            mem_bytes = ng_games[g]->image_end;
    mem = calloc(1, mem_bytes);
    if (!mem) {
        printf("FAILED versions_test: no memory for the stand-in game\n");
        return 1;
    }
    profiles();
    xml_versions(dir);
    ultrawide_01_003_001();
    ng_patch_reset();
    free(mem);
    printf("%s versions_test (%u profiles)\n", fails ? "FAILED" : "ok", ng_game_count);
    return fails != 0;
}
