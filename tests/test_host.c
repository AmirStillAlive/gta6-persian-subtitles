#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../pack.h"
#include "../gfx_merge.h"
#include "../zip_pack.h"
#include "../filter.h"
#include "../win_minimal.h"

static int g_failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); \
        g_failures++; \
    } \
} while (0)

static void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void test_chacha_header(void) {
    uint8_t enc[64] = {
        0xae,0xf5,0xf5,0x9c,0xd5,0x1f,0x2c,0x4f,0xce,0x10,0x0a,0xf3,0x90,0x2a,0x3e,0x84,
        0x5d,0x69,0xf2,0xcb,0xb4,0x55,0x76,0x79,0x9f,0x86,0xa2,0x55,0x40,0x45,0xbc,0xde,
        0x88,0xb8,0x4e,0xd9,0x2c,0xf5,0x9d,0xf5,0x53,0x81,0xa4,0x5a,0xe4,0x4d,0xc0,0xc6,
        0xd7,0xfb,0x51,0x2d,0xf7,0x7d,0x61,0x8d,0xb6,0x1c,0xaf,0x26,0x4b,0x4c,0x7b,0xe5
    };
    uint8_t key[32], nonce[12];
    tr_key_get_default(key, nonce);
    chacha20_xor(key, nonce, enc, sizeof(enc), 0);

    CHECK(memcmp(enc, "TRP1", 4) == 0, "decrypted magic should be TRP1");
    uint32_t nsec = 0, off0 = 0, sz0 = 0;
    memcpy(&nsec, enc + 4, 4);
    memcpy(&off0, enc + 56, 4);
    memcpy(&sz0, enc + 60, 4);
    CHECK(nsec == 2, "nsec should be 2");
    CHECK(strcmp((const char *)(enc + 8), "dict") == 0, "sec0 name should be dict");
    CHECK(off0 == 0x78u, "sec0 off should be 0x78");
    CHECK(sz0 == 53293496u, "sec0 size should be 53293496");
    printf("PASS: test_chacha_header (nsec=%u, sec0=%s, off=0x%x, sz=%u)\n",
           nsec, (const char *)(enc + 8), off0, sz0);
}

static void test_trd1_lookup(void) {
    /* Build a synthetic TRP1 with 1 dict (TRD1) + 1 font section */
    const char *s0 = "fa_wildcard";
    const char *s1 = "fa_variant_a";
    const char *s2 = "fa_variant_b";
    uint32_t off0 = 0;
    uint32_t off1 = off0 + (uint32_t)strlen(s0) + 1;
    uint32_t off2 = off1 + (uint32_t)strlen(s1) + 1;
    uint32_t str_sz = off2 + (uint32_t)strlen(s2) + 1;

    uint32_t dict_sz = 16 + 3 * 12 + str_sz;
    uint8_t dict[256];
    memset(dict, 0, sizeof(dict));
    write_u32_le(dict + 0, TRD1_MAGIC);
    write_u32_le(dict + 4, 3);
    write_u32_le(dict + 8, str_sz);

    /* Sorted by key_hash: 0x1000, 0x1000, 0x2000 */
    write_u32_le(dict + 16 + 0,  0x1000u);
    write_u32_le(dict + 16 + 4,  0u); /* wildcard */
    write_u32_le(dict + 16 + 8,  off0);

    write_u32_le(dict + 16 + 12, 0x1000u);
    write_u32_le(dict + 16 + 16, fnv1a_32("Hello there."));
    write_u32_le(dict + 16 + 20, off1);

    write_u32_le(dict + 16 + 24, 0x2000u);
    write_u32_le(dict + 16 + 28, fnv1a_32("Second line!"));
    write_u32_le(dict + 16 + 32, off2);

    memcpy(dict + 16 + 36 + off0, s0, strlen(s0) + 1);
    memcpy(dict + 16 + 36 + off1, s1, strlen(s1) + 1);
    memcpy(dict + 16 + 36 + off2, s2, strlen(s2) + 1);

    uint8_t trp[512];
    memset(trp, 0, sizeof(trp));
    write_u32_le(trp + 0, TRP1_MAGIC);
    write_u32_le(trp + 4, 2);
    uint32_t d_off = 8 + 2 * 56;
    strcpy((char *)(trp + 8), "dict");
    write_u32_le(trp + 8 + 48, d_off);
    write_u32_le(trp + 8 + 52, dict_sz);
    memcpy(trp + d_off, dict, dict_sz);

    uint32_t f_off = d_off + dict_sz;
    strcpy((char *)(trp + 8 + 56), "gfxfontlib_efigs.gfx");
    write_u32_le(trp + 8 + 56 + 48, f_off);
    write_u32_le(trp + 8 + 56 + 52, 8);
    memcpy(trp + f_off, "GFX\x0a\x08\x00\x00\x00", 8);

    persian_pack_t pack;
    memset(&pack, 0, sizeof(pack));
    CHECK(trp1_parse(trp, f_off + 8, &pack) == 0, "trp1_parse should succeed");
    CHECK(pack.entry_count == 3, "entry_count should be 3");
    CHECK(pack.font_count == 1, "font_count should be 1");
    CHECK(pack.primary_font_size == 8, "primary_font_size should be 8");

    const char *r1 = trd1_lookup(&pack, 0x1000u, "Hello there.");
    CHECK(r1 && strcmp(r1, "fa_variant_a") == 0, "exact fnv1a match should win over wildcard");
    const char *r2 = trd1_lookup(&pack, 0x1000u, "Other text.");
    CHECK(r2 && strcmp(r2, "fa_wildcard") == 0, "wildcard fnv1a==0 fallback should match");
    const char *r3 = trd1_lookup(&pack, 0x2000u, "Second line!");
    CHECK(r3 && strcmp(r3, "fa_variant_b") == 0, "second key should match");
    const char *r4 = trd1_lookup(&pack, 0x2000u, "Wrong text");
    CHECK(r4 == NULL, "mismatched fnv1a with no wildcard should return NULL");
    const char *r5 = trd1_lookup(&pack, 0x9999u, "Anything");
    CHECK(r5 == NULL, "missing key should return NULL");

    printf("PASS: test_trd1_lookup\n");
}

static void test_dialogue_filter(void) {
    filter_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.mode = FILTER_MODE_DIALOGUE;
    cfg.allow_caller = CALLER_FILTER_BOTH;

    struct {
        const char *text;
        int expect;
    } cases[] = {
        /* Reject: menus, HUD, buttons, tokens */
        { "SETTINGS", 0 },
        { "AUDIO", 0 },
        { "DISPLAY", 0 },
        { "ON", 0 },
        { "OFF", 0 },
        { "BACK", 0 },
        { "RESUME", 0 },
        { "MAP", 0 },
        { "Pause Menu", 0 },
        { "Load Game", 0 },
        { "Save Game", 0 },
        { "Frame Generation", 0 },
        { "Ray Reconstruction", 0 },
        { "Invert Look", 0 },
        { "Control Type", 0 },
        { "Main Menu", 0 },
        { "Exit Game", 0 },
        { "Graphics", 0 },
        { "Press ~INPUT_ACCEPT~ to continue.", 0 },
        { "Move ~PAD_LSTICK~ to steer.", 0 },
        { "~BLIP_CASH_BAG~ Collect the bag.", 0 },
        { "Cash: ~1~", 0 },
        { "Distance: %d m", 0 },
        { "Hello %s!", 0 },
        { "100%", 0 },
        { "Aspect Ratio: 16:9", 0 },
        { "~b~Tip:~b~ Visit ~b~Options / Store~b~ to view info.", 0 },
        { "~b~Hint:~b~ Look around the room.", 0 },

        /* Accept: spoken dialogue */
        { "We need to get out of here now.", 1 },
        { "~z~Hey, watch where you're going!", 1 },
        { "~s~Did you hear that?", 1 },
        { "Jason: Get in the car, Lucia.", 1 },
        { "Yeah.", 1 },
        { "Hold on, wait a second...", 1 },
        { "No, that's not what I meant — trust me.", 1 },
        { "I told you we shouldn't have stopped back there", 1 },
        { "~z~Wait-- did the alarm just go off?", 1 },
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const char *reason = NULL;
        int got = should_translate_dialogue(cases[i].text, 0x1234u, 1u, 0x100000u, 0x0375d2b3u, &cfg, &reason);
        if (got != cases[i].expect) {
            fprintf(stderr, "FAIL: filter('%s') got=%d expect=%d reason=%s\n",
                    cases[i].text, got, cases[i].expect, reason ? reason : "?");
            g_failures++;
        }
    }

    /* Test mode=all */
    cfg.mode = FILTER_MODE_ALL;
    CHECK(should_translate_dialogue("SETTINGS", 1, 0, 0, 0, &cfg, NULL) == 1, "mode=all accepts SETTINGS");

    /* Test allow_banks / deny_banks / allow_vtables / deny_vtables */
    cfg.mode = FILTER_MODE_DIALOGUE;
    cfg.allow_banks[0] = 7;
    cfg.allow_bank_count = 1;
    CHECK(should_translate_dialogue("Hello there.", 1, 7, 0x1000, 0, &cfg, NULL) == 1, "allow_banks accepts bank 7");
    CHECK(should_translate_dialogue("Hello there.", 1, 8, 0x1000, 0, &cfg, NULL) == 0, "allow_banks rejects bank 8");

    cfg.deny_banks[0] = 7;
    cfg.deny_bank_count = 1;
    CHECK(should_translate_dialogue("Hello there.", 1, 7, 0x1000, 0, &cfg, NULL) == 0, "deny_banks overrides allow_banks");

    cfg.allow_bank_count = 0;
    cfg.deny_bank_count = 0;
    cfg.allow_caller = CALLER_FILTER_GETTEXT;
    CHECK(should_translate_dialogue("Hello there.", 1, 0, 0, 0x0375d2b3u, &cfg, NULL) == 1, "caller gettext accepted");
    CHECK(should_translate_dialogue("Hello there.", 1, 0, 0, 0x00c3f497u, &cfg, NULL) == 0, "caller textobj rejected");

    printf("PASS: test_dialogue_filter (%zu cases + overrides)\n", sizeof(cases) / sizeof(cases[0]));
}

static void write_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32_le(const uint8_t *p) {
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void test_gfx_merge(void) {
    /* Build a minimal uncompressed GFX movie with 1 DefineFont3 ('futura_book', id=1)
     * having WideCodes=1, WideOffsets=0 (to also verify upgrade to WideOffsets=1!), HasLayout=1,
     * 2 ASCII glyphs ('A'=0x41, 'B'=0x42), 1 kerning record ('A','B',-42),
     * 1 DefineFontAlignZones (tag 73, id=1) and End (tag 0). */
    const char *fname = "futura_book";
    uint8_t nlen = (uint8_t)(strlen(fname) + 1);
    uint8_t body[256];
    memset(body, 0, sizeof(body));
    size_t p = 0;
    write_u16_le(body + p, 1); p += 2;         /* font_id = 1 */
    body[p++] = 0x84;                          /* HasLayout | WideCodes (no WideOffsets) */
    body[p++] = 0x00;                          /* lang */
    body[p++] = nlen;
    memcpy(body + p, fname, nlen); p += nlen;
    write_u16_le(body + p, 2); p += 2;         /* num_glyphs = 2 */
    /* offset_table (3 * u16 = 6 bytes): shape0 len=4, shape1 len=3 */
    write_u16_le(body + p, 6); p += 2;
    write_u16_le(body + p, 10); p += 2;
    write_u16_le(body + p, 13); p += 2;
    /* shape 0 ('A'): unique bytes */
    body[p++] = 0xDE; body[p++] = 0xAD; body[p++] = 0xBE; body[p++] = 0xEF;
    /* shape 1 ('B'): unique bytes */
    body[p++] = 0xCA; body[p++] = 0xFE; body[p++] = 0x01;
    /* code_table (2 * u16) */
    write_u16_le(body + p, 0x0041); p += 2;
    write_u16_le(body + p, 0x0042); p += 2;
    /* layout header: ascent=12345, descent=3456, leading=789 */
    write_u16_le(body + p, 12345); p += 2;
    write_u16_le(body + p, 3456); p += 2;
    write_u16_le(body + p, 789); p += 2;
    /* advance_table: 'A'=1111, 'B'=2222 */
    write_u16_le(body + p, 1111); p += 2;
    write_u16_le(body + p, 2222); p += 2;
    /* bounds_table: two 1-byte empty rects */
    body[p++] = 0x00; body[p++] = 0x00;
    /* kerning_table: count=1 ('A','B',-42) */
    write_u16_le(body + p, 1); p += 2;
    write_u16_le(body + p, 0x0041); p += 2;
    write_u16_le(body + p, 0x0042); p += 2;
    write_u16_le(body + p, (uint16_t)(-42)); p += 2;

    uint8_t orig[512];
    memset(orig, 0, sizeof(orig));
    size_t op = 0;
    memcpy(orig + op, "GFX", 3); op += 3;
    orig[op++] = 42;
    op += 4; /* FileLength placeholder */
    orig[op++] = 0x00; /* 1-byte RECT */
    op += 4; /* frame rate + count */
    /* DefineFont3 tag (75) long header */
    write_u16_le(orig + op, (uint16_t)((75u << 6) | 0x3fu)); op += 2;
    write_u32_le(orig + op, (uint32_t)p); op += 4;
    memcpy(orig + op, body, p); op += p;
    /* DefineFontAlignZones tag (73) for font_id=1 */
    write_u16_le(orig + op, (uint16_t)((73u << 6) | 4u)); op += 2;
    write_u16_le(orig + op, 1); op += 2;
    body[0] = 0; orig[op++] = 0; orig[op++] = 0;
    /* End tag (0) */
    write_u16_le(orig + op, 0); op += 2;
    write_u32_le(orig + 4, (uint32_t)op);

    /* Load real Persian GFX from /tmp if available, else from build/persian_subtitles.zip */
    uint8_t *fa = NULL;
    size_t fa_sz = 0;
    persian_pack_t zpk;
    int from_zip = 0;
    FILE *ff = fopen("/tmp/persian_gfxfontlib_efigs.gfx", "rb");
    if (ff) {
        fseek(ff, 0, SEEK_END);
        fa_sz = (size_t)ftell(ff);
        fseek(ff, 0, SEEK_SET);
        fa = (uint8_t *)malloc(fa_sz);
        CHECK(fa && fread(fa, 1, fa_sz, ff) == fa_sz, "read persian gfx");
        fclose(ff);
    } else {
        FILE *fz = fopen("build/persian_subtitles.zip", "rb");
        if (!fz) {
            fprintf(stderr, "FAIL: neither /tmp/persian_gfxfontlib_efigs.gfx nor build/persian_subtitles.zip found\n");
            g_failures++;
            return;
        }
        fseek(fz, 0, SEEK_END);
        size_t zsz = (size_t)ftell(fz);
        fseek(fz, 0, SEEK_SET);
        uint8_t *zbuf = (uint8_t *)malloc(zsz);
        CHECK(zbuf && fread(zbuf, 1, zsz, fz) == zsz, "read zip for test_gfx_merge");
        fclose(fz);
        CHECK(zip_load_persian_pack(zbuf, zsz, &zpk, malloc, free) == 0, "load zip for test_gfx_merge");
        free(zbuf);
        fa = (uint8_t *)zpk.primary_font;
        fa_sz = zpk.primary_font_size;
        from_zip = 1;
    }

    size_t cap = op + fa_sz + 0x100000u;
    uint8_t *merged = (uint8_t *)malloc(cap);
    size_t merged_sz = 0;
    gfx_merge_stats_t st;
    int rc = gfx_merge_persian_fonts(orig, op, fa, fa_sz, merged, cap, &merged_sz, &st);
    CHECK(rc == 0, "gfx_merge_persian_fonts should succeed");
    CHECK(st.orig_fonts == 1 && st.matched_fonts == 1 && st.modified_fonts == 1, "should merge 1 font");
    CHECK(st.added_glyphs_total >= 189u, "should add >=189 Persian glyphs");
    CHECK(st.skipped_align_zones == 1, "should skip DefineFontAlignZones for modified font");
    CHECK(read_u32_le(merged + 4) == merged_sz, "FileLength header should match merged_sz");

    /* Parse merged DefineFont3 and verify original 'A' glyph, metrics, kerning, and sorted CodeTable */
    size_t mp = 13;
    int found_font = 0, found_align = 0;
    while (mp + 2 <= merged_sz) {
        uint16_t tc = read_u16_le(merged + mp); mp += 2;
        uint16_t tt = tc >> 6;
        uint32_t tl = tc & 0x3f;
        if (tl == 0x3f) { tl = read_u32_le(merged + mp); mp += 4; }
        if (tt == 73) found_align = 1;
        if (tt == 75) {
            found_font = 1;
            const uint8_t *b = merged + mp;
            uint8_t flags = b[2];
            uint8_t nl = b[4];
            uint16_t ng = read_u16_le(b + 5 + nl);
            CHECK((flags & 0x8c) == 0x8c, "merged flags should have HasLayout|WideOffsets|WideCodes");
            CHECK(ng == 2 + st.added_glyphs_total, "merged glyph count");
            size_t oo = 5 + nl + 2;
            uint32_t off0 = read_u32_le(b + oo);
            uint32_t off1 = read_u32_le(b + oo + 4);
            uint32_t ct_rel = read_u32_le(b + oo + ng * 4);
            CHECK(off1 - off0 == 4 && memcmp(b + oo + off0, "\xDE\xAD\xBE\xEF", 4) == 0,
                  "original 'A' shape bytes preserved verbatim");
            size_t cto = oo + ct_rel;
            uint16_t prev = 0;
            int has_alef = 0, has_guillemet = 0, sorted = 1;
            for (uint32_t k = 0; k < ng; k++) {
                uint16_t cp = read_u16_le(b + cto + k * 2);
                if (k > 0 && cp <= prev) sorted = 0;
                if (cp == 0x0627) has_alef = 1;
                if (cp == 0x00AB) has_guillemet = 1;
                prev = cp;
            }
            CHECK(sorted, "merged CodeTable must be strictly sorted");
            CHECK(has_alef, "merged font must contain Arabic/Persian alef U+0627");
            CHECK(has_guillemet, "merged font must contain guillemet U+00AB");
            size_t lo = cto + ng * 2;
            CHECK(read_u16_le(b + lo) == 12345 && read_u16_le(b + lo + 2) == 3456 && read_u16_le(b + lo + 4) == 789,
                  "original ascent/descent/leading preserved verbatim");
            CHECK(read_u16_le(b + lo + 6) == 1111, "original 'A' advance preserved verbatim");
        }
        mp += tl;
        if (tt == 0) break;
    }
    CHECK(found_font && !found_align, "merged GFX should have DefineFont3 and skip stale AlignZones");

    printf("PASS: test_gfx_merge (added=%u, merged_bytes=%zu, skipped_align=%u)\n",
           st.added_glyphs_total, merged_sz, st.skipped_align_zones);
    free(merged);
    if (from_zip) {
        free((void *)zpk.primary_font);
        free((void *)zpk.entries);
        free(zpk.owned_buf);
    } else {
        free(fa);
    }
}

static void test_zip_pack(void) {
    FILE *fz = fopen("build/persian_subtitles.zip", "rb");
    if (!fz) {
        fprintf(stderr, "FAIL: missing build/persian_subtitles.zip\n");
        g_failures++;
        return;
    }
    fseek(fz, 0, SEEK_END);
    size_t zsz = (size_t)ftell(fz);
    fseek(fz, 0, SEEK_SET);
    uint8_t *zbuf = (uint8_t *)malloc(zsz);
    CHECK(zbuf && fread(zbuf, 1, zsz, fz) == zsz, "read persian_subtitles.zip");
    fclose(fz);

    persian_pack_t pk;
    int rc = zip_load_persian_pack(zbuf, zsz, &pk, malloc, free);
    free(zbuf);
    CHECK(rc == 0, "zip_load_persian_pack should succeed");
    if (rc != 0) {
        fprintf(stderr, "zip_load_persian_pack rc=%d\n", rc);
        return;
    }

    CHECK(pk.entry_count == 553090u, "ZIP dict entry_count should be 553090");
    CHECK(pk.font_count == 1u, "ZIP font_count should be 1");
    CHECK(pk.primary_font != NULL && pk.primary_font_size > 0 && pk.primary_font_size < 1000000u,
          "stripped persian_font.gfx should be < 1 MB");

    uint32_t sample_keys[3] = { 0x8666c54bu, 0xf8a5717fu, 0x046dd79du };
    for (int i = 0; i < 3; i++) {
        const char *tr = trd1_lookup(&pk, sample_keys[i], "");
        CHECK(tr != NULL && tr[0] != '\0', "sample key lookup from ZIP TSV should succeed");
    }

    /* Verify gfx_merge_persian_fonts works with stripped persian_font.gfx from ZIP */
    const char *fname = "futura_book";
    uint8_t nlen = (uint8_t)(strlen(fname) + 1);
    uint8_t body[256];
    memset(body, 0, sizeof(body));
    size_t p = 0;
    write_u16_le(body + p, 1); p += 2;
    body[p++] = 0x84; /* HasLayout | WideCodes */
    body[p++] = 0x00;
    body[p++] = nlen;
    memcpy(body + p, fname, nlen); p += nlen;
    write_u16_le(body + p, 2); p += 2;
    write_u16_le(body + p, 6); p += 2;
    write_u16_le(body + p, 10); p += 2;
    write_u16_le(body + p, 13); p += 2;
    body[p++] = 0xDE; body[p++] = 0xAD; body[p++] = 0xBE; body[p++] = 0xEF;
    body[p++] = 0xCA; body[p++] = 0xFE; body[p++] = 0x01;
    write_u16_le(body + p, 0x0041); p += 2;
    write_u16_le(body + p, 0x0042); p += 2;
    write_u16_le(body + p, 12345); p += 2;
    write_u16_le(body + p, 3456); p += 2;
    write_u16_le(body + p, 789); p += 2;
    write_u16_le(body + p, 1111); p += 2;
    write_u16_le(body + p, 2222); p += 2;
    body[p++] = 0x00; body[p++] = 0x00;
    write_u16_le(body + p, 1); p += 2;
    write_u16_le(body + p, 0x0041); p += 2;
    write_u16_le(body + p, 0x0042); p += 2;
    write_u16_le(body + p, (uint16_t)(-42)); p += 2;

    uint8_t orig[512];
    memset(orig, 0, sizeof(orig));
    size_t op = 0;
    memcpy(orig + op, "GFX", 3); op += 3;
    orig[op++] = 42;
    op += 4;
    orig[op++] = 0x00;
    op += 4;
    write_u16_le(orig + op, (uint16_t)((75u << 6) | 0x3fu)); op += 2;
    write_u32_le(orig + op, (uint32_t)p); op += 4;
    memcpy(orig + op, body, p); op += p;
    write_u16_le(orig + op, 0); op += 2;
    write_u32_le(orig + 4, (uint32_t)op);

    size_t cap = op + pk.primary_font_size + 0x100000u;
    uint8_t *merged = (uint8_t *)malloc(cap);
    size_t merged_sz = 0;
    gfx_merge_stats_t st;
    int mrc = gfx_merge_persian_fonts(orig, op, pk.primary_font, pk.primary_font_size,
                                      merged, cap, &merged_sz, &st);
    CHECK(mrc == 0, "merge with ZIP stripped persian_font.gfx should succeed");
    CHECK(st.added_glyphs_total == 189u, "ZIP stripped futura_book should inject exact 189 Persian/punctuation glyphs (←→♪ come from original font)");
    printf("PASS: test_zip_pack (zip=%zu B, entries=%u, font=%u B, added=%u, merged=%zu B)\n",
           zsz, pk.entry_count, pk.primary_font_size, st.added_glyphs_total, merged_sz);

    free(merged);
    free((void *)pk.primary_font);
    free((void *)pk.entries);
    free(pk.owned_buf);
}

static void test_zip_edge_cases(void) {
    /* RFC / IEEE 802.3 CRC-32 test vector */
    CHECK(zip_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u, "zip_crc32 standard vector");

    /* Build a minimal synthetic STORE ZIP containing:
     *  - subtitles.tsv with UTF-8 BOM, CRLF, # comment, 0x prefix, unsorted keys, and invalid 9-digit hex key
     *  - persian_font.gfx with tiny GFX header */
    const char *tsv_raw =
        "\xef\xbb\xbf"
        "# comment line\r\n"
        "00000020\tsecond\r\n"
        "123456789\tshould_ignore_overflow\r\n"
        "0x0000000a\tfirst\r\n"
        "\r\n";
    const size_t tsv_len = strlen(tsv_raw);
    const uint8_t gfx_raw[8] = { 'G', 'F', 'X', 42, 8, 0, 0, 0 };
    const size_t gfx_len = sizeof(gfx_raw);

    const char *n1 = "subtitles.tsv";
    const char *n2 = "persian_font.gfx";
    uint16_t n1l = (uint16_t)strlen(n1);
    uint16_t n2l = (uint16_t)strlen(n2);
    uint32_t c1 = zip_crc32((const uint8_t *)tsv_raw, tsv_len);
    uint32_t c2 = zip_crc32(gfx_raw, gfx_len);

    uint8_t zbuf[1024];
    memset(zbuf, 0, sizeof(zbuf));
    size_t p = 0;

    /* Local header 1 */
    uint32_t lh1 = (uint32_t)p;
    write_u32_le(zbuf + p, 0x04034b50u); p += 4;
    write_u16_le(zbuf + p, 20); p += 2;
    p += 4; /* flags + method=0 (STORE) */
    p += 4; /* mod time/date */
    write_u32_le(zbuf + p, c1); p += 4;
    write_u32_le(zbuf + p, (uint32_t)tsv_len); p += 4;
    write_u32_le(zbuf + p, (uint32_t)tsv_len); p += 4;
    write_u16_le(zbuf + p, n1l); p += 2;
    write_u16_le(zbuf + p, 0); p += 2;
    memcpy(zbuf + p, n1, n1l); p += n1l;
    memcpy(zbuf + p, tsv_raw, tsv_len); p += tsv_len;

    /* Local header 2 */
    uint32_t lh2 = (uint32_t)p;
    write_u32_le(zbuf + p, 0x04034b50u); p += 4;
    write_u16_le(zbuf + p, 20); p += 2;
    p += 4;
    p += 4;
    write_u32_le(zbuf + p, c2); p += 4;
    write_u32_le(zbuf + p, (uint32_t)gfx_len); p += 4;
    write_u32_le(zbuf + p, (uint32_t)gfx_len); p += 4;
    write_u16_le(zbuf + p, n2l); p += 2;
    write_u16_le(zbuf + p, 0); p += 2;
    memcpy(zbuf + p, n2, n2l); p += n2l;
    memcpy(zbuf + p, gfx_raw, gfx_len); p += gfx_len;

    /* Central directory */
    uint32_t cd_off = (uint32_t)p;
    /* CD entry 1 */
    write_u32_le(zbuf + p, 0x02014b50u); p += 4;
    write_u16_le(zbuf + p, 20); p += 2;
    write_u16_le(zbuf + p, 20); p += 2;
    p += 4;
    p += 4;
    write_u32_le(zbuf + p, c1); p += 4;
    write_u32_le(zbuf + p, (uint32_t)tsv_len); p += 4;
    write_u32_le(zbuf + p, (uint32_t)tsv_len); p += 4;
    write_u16_le(zbuf + p, n1l); p += 2;
    p += 12; /* extra, comment, disk, int attr, ext attr */
    write_u32_le(zbuf + p, lh1); p += 4;
    memcpy(zbuf + p, n1, n1l); p += n1l;

    /* CD entry 2 */
    write_u32_le(zbuf + p, 0x02014b50u); p += 4;
    write_u16_le(zbuf + p, 20); p += 2;
    write_u16_le(zbuf + p, 20); p += 2;
    p += 4;
    p += 4;
    write_u32_le(zbuf + p, c2); p += 4;
    write_u32_le(zbuf + p, (uint32_t)gfx_len); p += 4;
    write_u32_le(zbuf + p, (uint32_t)gfx_len); p += 4;
    write_u16_le(zbuf + p, n2l); p += 2;
    p += 12;
    write_u32_le(zbuf + p, lh2); p += 4;
    memcpy(zbuf + p, n2, n2l); p += n2l;

    uint32_t cd_sz = (uint32_t)p - cd_off;
    /* EOCD with a comment containing a fake EOCD signature PK\x05\x06 */
    const uint8_t comment[8] = { 'P', 'K', 0x05, 0x06, 't', 'e', 's', 't' };
    write_u32_le(zbuf + p, 0x06054b50u); p += 4;
    p += 4; /* disk nums */
    write_u16_le(zbuf + p, 2); p += 2;
    write_u16_le(zbuf + p, 2); p += 2;
    write_u32_le(zbuf + p, cd_sz); p += 4;
    write_u32_le(zbuf + p, cd_off); p += 4;
    write_u16_le(zbuf + p, (uint16_t)sizeof(comment)); p += 2;
    memcpy(zbuf + p, comment, sizeof(comment)); p += sizeof(comment);

    persian_pack_t pk;
    int rc = zip_load_persian_pack(zbuf, p, &pk, malloc, free);
    CHECK(rc == 0, "synthetic STORE zip with BOM/CRLF/comments/fake EOCD should load");
    if (rc == 0) {
        CHECK(pk.entry_count == 2u, "9-digit hex overflow key must be ignored (expect 2 entries)");
        const char *a = trd1_lookup(&pk, 0x0au, "");
        const char *b = trd1_lookup(&pk, 0x20u, "");
        CHECK(a && strcmp(a, "first") == 0, "sorted lookup for 0x0a should return first");
        CHECK(b && strcmp(b, "second") == 0, "sorted lookup for 0x20 should return second");
        CHECK(trd1_lookup(&pk, 0x23456789u, "") == NULL, "overflowed 9-digit key must not be inserted");
        free((void *)pk.primary_font);
        free((void *)pk.entries);
        free(pk.owned_buf);
    }
    printf("PASS: test_zip_edge_cases\n");
}

int main(void) {
    test_chacha_header();
    test_trd1_lookup();
    test_dialogue_filter();
    test_gfx_merge();
    test_zip_pack();
    test_zip_edge_cases();
    if (g_failures > 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("ALL HOST TESTS PASSED\n");
    return 0;
}
