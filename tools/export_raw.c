#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "../pack.h"

int main(int argc, char **argv) {
    if (argc != 4) {
        fprintf(stderr, "Usage: %s <input.elf> <out_subtitles.tsv> <out_full_font.gfx>\n", argv[0]);
        return 1;
    }

    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        fprintf(stderr, "Failed to open %s\n", argv[1]);
        return 2;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 2;
    }
    long lsz = ftell(f);
    if (lsz <= 0) {
        fclose(f);
        return 2;
    }
    size_t fsz = (size_t)lsz;
    fseek(f, 0, SEEK_SET);

    uint8_t *elf = (uint8_t *)malloc(fsz);
    if (!elf || fread(elf, 1, fsz, f) != fsz) {
        free(elf);
        fclose(f);
        fprintf(stderr, "Failed to read ELF\n");
        return 3;
    }
    fclose(f);

    uint64_t off = 0, sz = 0, addr = 0;
    if (elf64_find_section(elf, fsz, ".arabic_pack", &off, &sz, &addr) != 0) {
        free(elf);
        fprintf(stderr, "Missing .arabic_pack section\n");
        return 4;
    }

    uint8_t kt_a[44], kt_b[44], kt_p[44], key[32], nonce[12];
    elf64_find_key_tables(elf, fsz, kt_a, kt_b, kt_p);
    tr_key_get_from_tables(kt_a, kt_b, kt_p, key, nonce);

    uint8_t *pack_buf = elf + off;
    chacha20_xor(key, nonce, pack_buf, (size_t)sz, 0);

    persian_pack_t pk;
    if (trp1_parse(pack_buf, (size_t)sz, &pk) != 0) {
        free(elf);
        fprintf(stderr, "TRP1 parse failed\n");
        return 5;
    }

    FILE *ft = fopen(argv[2], "wb");
    if (!ft) {
        free(elf);
        fprintf(stderr, "Failed to open %s for write\n", argv[2]);
        return 6;
    }
    for (uint32_t i = 0; i < pk.entry_count; i++) {
        uint32_t kh = pk.entries[i].key_hash;
        uint32_t so = pk.entries[i].str_off;
        if (so >= pk.strings_size) continue;
        const char *s = pk.strings + so;
        fprintf(ft, "%08x\t%s\n", kh, s);
    }
    fclose(ft);

    if (!pk.primary_font || pk.primary_font_size == 0) {
        free(elf);
        fprintf(stderr, "Missing primary font section\n");
        return 7;
    }
    FILE *ff = fopen(argv[3], "wb");
    if (!ff) {
        free(elf);
        fprintf(stderr, "Failed to open %s for write\n", argv[3]);
        return 8;
    }
    if (fwrite(pk.primary_font, 1, pk.primary_font_size, ff) != pk.primary_font_size) {
        fclose(ff);
        free(elf);
        fprintf(stderr, "Failed to write font\n");
        return 9;
    }
    fclose(ff);

    printf("Exported %u entries -> %s, font %u bytes -> %s\n",
           pk.entry_count, argv[2], pk.primary_font_size, argv[3]);
    free(elf);
    return 0;
}
