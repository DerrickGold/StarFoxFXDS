/* The picture the Super FX draws into on the title, in flight and in most
 * scenes: 28 columns of 24 tiles, 32 bytes each, at $2C00. Every frame the
 * game clears it, draws and copies both halves to video memory. With
 * GPU3D=1 only message text and the faces beside it still go there, so
 * most of it stays zero.
 *
 * Keep the tile rows of each half that may hold anything else. Clearing
 * writes only those, and the DMA compares only them and the rows the same
 * transfer left in video memory before (g_sr_dma_rows). A program this
 * file does not know, or a store by the CPU, counts as all rows. */
#ifndef STARFOXDS_PICTURE_H
#define STARFOXDS_PICTURE_H
#include "snesrecomp/platform_hooks.h"
#if defined(SF_HOST)
#include <stdio.h>
#include <stdlib.h>
#endif

enum {
    SF_PIC_AT = 0x2c00, SF_PIC_COLUMN = 768, SF_PIC_HALF = 14 * SF_PIC_COLUMN,
    SF_PIC_ROWS = SF_PIC_COLUMN / 32,
    SF_PIC_LEFT = 0x01b0cb, SF_PIC_RIGHT = 0x01b0e2,  /* clear one half if $01B2 is set */
};

static struct { uint8_t from, to; } sf_pic[2] = {{0, SF_PIC_ROWS}, {0, SF_PIC_ROWS}};

static void sf_pic_add(unsigned from, unsigned to)
{
    if (to > SF_PIC_ROWS) { from = 0; to = SF_PIC_ROWS; }
    for (unsigned half = 0; half < 2 && from < to; ++half) {
        const bool empty = sf_pic[half].from >= sf_pic[half].to;
        if (empty || from < sf_pic[half].from) sf_pic[half].from = (uint8_t)from;
        if (empty || to > sf_pic[half].to) sf_pic[half].to = (uint8_t)to;
    }
}

/* The CPU reaches the chip's memory while no program runs. */
static void sf_pic_stores(SrGsu *g)
{
    if (!g->ram_stored) return;
    g->ram_stored = false;
    sf_pic_add(0, SF_PIC_ROWS);
}

static void sf_pic_clear(SrGsu *g, unsigned half)
{
    sf_pic_stores(g);
    const unsigned from = sf_pic[half].from, to = sf_pic[half].to;
    uint8_t *p = g->ram + SF_PIC_AT + half * SF_PIC_HALF;
    if (from < to)
        for (unsigned column = 0; column < 14; ++column, p += SF_PIC_COLUMN)
            memset(p + 32u * from, 0, 32u * (to - from));
    sf_pic[half].from = sf_pic[half].to = 0;
}

/* $01:B0CB and $01:B0E2. Returns the instructions the original runs. */
static uint32_t sf_pic_clear_run(SrGsu *g)
{
    const unsigned half = g->pc == SF_PIC_RIGHT;
    const uint32_t start = g->pc & 0xffffu;
    g->r[0] = g->ram[0x01b2];
    if (!g->r[0]) return 8;
    sf_pic_clear(g, half);
    g->r[0] = 0;
    g->r[1] = (uint16_t)(SF_PIC_AT + (half + 1u) * SF_PIC_HALF);
    g->r[12] = 0;
    g->r[13] = (uint16_t)(start + 0x11u);
    return 12 + 4 * 0x1500;
}

/* Before a program this port does not draw itself. Those listed leave the
 * picture alone (tools/gpu3d/README.md), apart from the face, which takes
 * 4 columns of 40 lines from line $0028. */
static void sf_pic_launch(const SrGsu *g)
{
    switch (g->pc) {
    case 0x01823e: case 0x018295: case 0x01b17f: case 0x06fb87: case 0x0181aa:
        return;
    case 0x01d15b: {
        const unsigned y = g->ram[0x28] | (unsigned)g->ram[0x29] << 8;
        sf_pic_add(y >> 3, (y >> 3) + 5u + ((y & 7u) != 0));
        return;
    }
    default: sf_pic_add(0, SF_PIC_ROWS);
    }
}

/* The half of the picture that a DMA of `bytes` from offset `at` of the
 * chip's memory sends, or -1. */
static int sf_pic_half(uint32_t at, uint32_t bytes)
{
    if (bytes != SF_PIC_HALF) return -1;
    return at == SF_PIC_AT ? 0 : at == SF_PIC_AT + SF_PIC_HALF ? 1 : -1;
}

#if defined(SF_HOST)
/* The host has no platform hooks. It proves the rows at every DMA. */
static void sf_pic_check(SrGsu *g, uint32_t source, uint32_t bytes)
{
    const int half = (source >> 16 & 0x7fu) == 0x70u ? sf_pic_half(source & 0xffffu, bytes) : -1;
    if (half < 0) return;
    sf_pic_stores(g);
    const uint8_t *src = g->ram + (source & 0xffffu);
    const unsigned from = sf_pic[half].from, to = sf_pic[half].to;
    static unsigned long copies, rows;
    if (!copies && getenv("SF_PICTURE_LOG")) fprintf(stderr, "picture: checking every copy\n");
    ++copies;
    rows += from < to ? to - from : 0u;
    if (!(copies & 1023u) && getenv("SF_PICTURE_LOG"))
        fprintf(stderr, "picture: %lu copies, %lu of %lu rows sent\n", copies, rows, copies * SF_PIC_ROWS);
    for (uint32_t i = 0; i < bytes; ++i) {
        const unsigned row = i % SF_PIC_COLUMN / 32u;
        if (!src[i] || (row >= from && row < to)) continue;
        fprintf(stderr, "picture: half %d column %u row %u is not in rows %u..%u\n", half,
                (unsigned)(i / SF_PIC_COLUMN), row, from, to);
        abort();
    }
}
#else
static SrGsu *sf_pic_gsu;
static bool sf_pic_rows(const uint8_t *src, uint32_t bytes, SrDmaRows *rows)
{
    SrGsu *g = sf_pic_gsu;
    if (src < g->ram || src >= g->ram + g->ram_size) return false;
    const int half = sf_pic_half((uint32_t)(src - g->ram), bytes);
    if (half < 0) return false;
    sf_pic_stores(g);
    *rows = (SrDmaRows){ SF_PIC_COLUMN, (uint16_t)(32u * sf_pic[half].from), (uint16_t)(32u * sf_pic[half].to) };
    return true;
}
#endif

static void sf_pic_start(SrGsu *g)
{
    g->ram_watch = SF_PIC_AT;
#if !defined(SF_HOST)
    sf_pic_gsu = g;
    g_sr_dma_rows = sf_pic_rows;
#endif
}
#endif
