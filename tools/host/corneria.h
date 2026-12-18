/* Opt-in host replay only. The US Rev 2 reference in tools/cadence
 * holds Start for nine video ticks per pulse. Locate the same scenes
 * from the preceding sample because the port coalesces idle waits.
 * No writes to guest state, dispatcher overrides or title warps. */
static uint32_t corneria_pad(const Ppu *p) {
    static const struct {
        unsigned reference, mode, phase, frame;
    } pulse[] = {
        {300, 2, 0x04, 39},  {900, 1, 0x00, 170}, {1200, 1, 0x18, 43},
        {1600, 1, 0x00, 176}, {2000, 2, 0x00, 92}, {2400, 1, 0x00, 88},
        {3300, 3, 0x08, 191}, {4000, 3, 0x22, 191}
    };
    static unsigned next, left;
    /* At reference tick 4000 GAMEFRAME is stationary. Count 41 changes
     * of the upload buffer, then 51 distinct VRAM updates. Require the
     * same net CRC change from the last swap (reference tick 3719). This
     * cue only controls Start. It cannot certify unchanged tile data. */
    static unsigned swaps, changes, held;
    static uint32_t first, previous;
    static int last_page = -1;
    bool map_ready = false;
    if (next == 7 && PPU_mode(p) == 3 && g_ram[0] == 0x22 && word(0x15bb) == 191) {
        int page = word(0x4a);
        uint32_t v = crc32_compute((const uint8_t *)p->vram, sizeof p->vram);
        if (last_page != page) {
            if (last_page >= 0) ++swaps;
            last_page = page;
            first = v;
            changes = held = 0;
        } else if (previous != v) {
            ++changes;
            held = 0;
        }
        ++held;
        previous = v;
        map_ready = swaps == 41 && changes == 51 && held >= 3 &&
            (v ^ first) == (0x00c51e0cu ^ 0xbdf3c7a3u) &&
            page == 0x3000 && word(0x4c) == 0 &&
            crc32_compute((const uint8_t *)p->cgram, sizeof p->cgram) == 0xdb8c67bf;
    }
    if (!left && next < sizeof pulse / sizeof pulse[0] &&
        PPU_mode(p) == pulse[next].mode && g_ram[0] == pulse[next].phase &&
        word(0x15bb) == pulse[next].frame &&
        (pulse[next].reference != 4000 || map_ready)) {
        if (pulse[next].reference == 4000) {
            fprintf(stderr, "map VRAM %08x (reference 00c51e0c)\n",
                    crc32_compute((const uint8_t *)p->vram, sizeof p->vram));
        }
        fprintf(stderr, "Corneria Start %u at host tick %d after reference tick %u\n",
                next + 1, (int)tick, pulse[next].reference);
        ++next;
        left = 9;
    }
    if (!left) return 0;
    --left;
    return 8u;
}
