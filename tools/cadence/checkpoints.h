/* Extra checkpoints for tools/cadence/cadence.c. Reads Snes9x's public
 * libretro save-state stream. Refuse unfamiliar block layouts.
 * See https://github.com/snes9xgit/snes9x/blob/185488c/snapshot.cpp
 * and https://github.com/snes9xgit/snes9x/blob/185488c/ppu.h */
static uint16_t screen[224][256];

static const uint8_t *block(const uint8_t *data, size_t length, const char *key, size_t size) {
    for (size_t pos = 14; pos + 11 <= length; ) {
        const uint8_t *p = data + pos;
        if (p[3] != ':' || p[10] != ':') break;
        size_t n = 0;
        for (unsigned i = 4; i < 10; ++i) {
            if (p[i] < '0' || p[i] > '9') fail("non-decimal Snes9x block length");
            n = 10*n + p[i] - '0';
        }
        pos += 11;
        if (n > length - pos) break;
        if (!memcmp(p, key, 3)) {
            if (n != size) break;
            return data + pos;
        }
        pos += n;
    }
    fail("missing or unsupported Snes9x v12 block");
    return NULL;
}

static unsigned be16(const uint8_t *p) { return ((unsigned)p[0] << 8) | p[1]; }

static unsigned distinct_words(const uint8_t *row) {
    unsigned count = 0;
    for (unsigned x = 0; x < 64; x += 2) {
        unsigned i = 0;
        while (i < x && word(row+i) != word(row+x)) i += 2;
        count += i == x;
    }
    return count;
}

/* REG and PPU words are serialized most significant byte first. FIL and
 * WRAM are byte arrays in the guest's own address order. */
static void state_row(FILE *f, const uint8_t *blob, size_t size, const uint8_t *ram) {
    if (size < 14 || memcmp(blob, "#!s9xsnp:0012\n", 14)) fail("requires Snes9x state v12");
    const uint8_t *regs = block(blob, size, "REG", 16);
    const uint8_t *cpu = block(blob, size, "CPU", 48);
    const uint8_t *ppu = block(blob, size, "PPU", 2652);
    const uint8_t *io = block(blob, size, "FIL", 32768);
    const uint8_t *vram = block(blob, size, "VRA", 65536);
    const uint8_t *gsu_ram = block(blob, size, "SRA", 524288);
    /* In state v12 the VMA and WRAM fields use 14 bytes, followed by
     * four 11-byte BG records. Six byte fields precede the palette.
     * 128 serialized 11-byte sprites and 19 bytes precede raw OAM. */
    enum { kBg = 14, kPalette = kBg + 4*11 + 6, kOam = kPalette + 512 + 128*11 + 19 };
    uint8_t palette[512];
    for (unsigned i = 0; i < 512; i++) palette[i] = ppu[kPalette + (i ^ 1)];
    fprintf(f, ",%02x%04x,%04x,%04x,%04x,%04x,%04x,%04x,%02x,%u,%u,%02x,%u,%u,"
               "%02x,%02x,%02x,%02x,%02x,%02x,%04x,%02x,%02x,%02x,%02x,%08lx,%08lx",
            regs[0], be16(regs+14), be16(regs+2), be16(regs+4), be16(regs+10),
            be16(regs+12), be16(regs+8), be16(regs+6), regs[1],
            cpu[44], cpu[47], io[0x4200], word(io+0x4207)&511, word(io+0x4209)&511,
            io[0x2100], io[0x2105], io[0x210b], io[0x212c], io[0x3038], io[0x303a],
            word(io+0x3030), ram[0x1200], ram[0x1260], ram[0x1f0d], ram[0x1f10],
            crc32(0, palette, sizeof palette), crc32(0, ppu + kOam, 544));
    for (unsigned n = 0; n < 3; n++) {
        const uint8_t *bg = ppu + kBg + 11*n;
        fprintf(f, ",%02x,%04x,%04x", io[0x2107 + n], be16(bg+2), be16(bg+4));
    }
    fprintf(f, ",%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,"
               "%08lx,%08lx,%08lx,%08lx,%08lx,%08lx",
            io[0x210a], io[0x210c], io[0x212d], io[0x212e], io[0x212f],
            io[0x2130], io[0x2131], io[0x4300], io[0x4301], io[0x4304], io[0x420c],
            crc32(0, vram, 0x5400), crc32(0, vram+0x6000, 0x5400),
            crc32(0, vram+0x5800, 0x800), crc32(0, vram+0xe000, 0x2000),
            crc32(0, gsu_ram+0x2c00, 0x5400), crc32(0, gsu_ram, 32768));
    /* For the initial Mode 2 layout these are the horizontal and vertical
     * offset rows. Keep the byte addresses explicit across mode changes. */
    fprintf(f, ",%04x,%u,%04x,%u",
            word(vram+0x5f00), distinct_words(vram+0x5f00),
            word(vram+0x5f40), distinct_words(vram+0x5f40));
}

static void u32be(FILE *f, uint32_t n) {
    for (int shift = 24; shift >= 0; shift -= 8) fputc((n >> shift) & 255, f);
}
static void chunk(FILE *f, const char *name, const uint8_t *p, unsigned n) {
    u32be(f, n);
    fwrite(name, 1, 4, f);
    uLong crc = crc32(0, (const uint8_t *)name, 4);
    if (n) {
        fwrite(p, 1, n, f);
        crc = crc32(crc, p, n);
    }
    u32be(f, crc);
}
static void picture(const char *directory, unsigned tick) {
    static uint8_t raw[224][1 + 256*3];
    for (unsigned y = 0; y < 224; ++y) {
        for (unsigned x = 0; x < 256; ++x) {
            uint16_t c = screen[y][x];
            raw[y][1+x*3] = (c >> 11) * 255 / 31;
            raw[y][2+x*3] = ((c >> 5) & 63) * 255 / 63;
            raw[y][3+x*3] = (c & 31) * 255 / 31;
        }
    }
    uLongf len = compressBound(sizeof raw);
    uint8_t *compressed = malloc(len);
    if (!compressed || compress(compressed, &len, (uint8_t *)raw, sizeof raw) != Z_OK)
        fail("could not encode RGB data");
    char path[1024];
    int n = snprintf(path, sizeof path, "%s/frame-%04u.png", directory, tick);
    if (n < 0 || (size_t)n >= sizeof path) fail("frame path too long");
    FILE *f = fopen(path, "wbx");
    if (!f) fail("frame path exists or unavailable");
    static const uint8_t ihdr[] = {0,0,1,0, 0,0,0,224, 8,2,0,0,0};
    fwrite("\211PNG\r\n\032\n", 1, 8, f);
    chunk(f, "IHDR", ihdr, sizeof ihdr);
    chunk(f, "IDAT", compressed, (unsigned)len);
    chunk(f, "IEND", NULL, 0);
    free(compressed);
    if (ferror(f) || fclose(f)) fail("picture write failed");
}
