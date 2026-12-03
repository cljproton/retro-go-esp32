/*
** Derived from nofrendo map004.c (MMC3), (c) 1998-2000 Matthew Conte.
** Distributed under the terms of the GNU Library General Public License v2.
**
** map198.c: Xiangfeng Cartoon's MMC3-like board used by the Chinese
** translation of 吞食天地II. PRG bank values >= $50 fold back into
** $00-$4F, and it has 4 KiB of extra WRAM at $5000-$5FFF.
*/

#include "nes/nes.h"

#define FIXED_BANK_LO 0x7E /* last 16K of this 1MiB variant */
#define FIXED_BANK_HI 0x7F

static uint8 extra_wram[4096];

/* FCEUmm mapper 198: bank values >= $50 must fold back into $00-$4F. */
static uint8 prg_bank(uint8 value)
{
    return value >= 0x50 ? (value & 0x4F) : value;
}

static struct
{
    uint8 counter;
    uint8 latch;
    uint8 enabled;
} irq;

static uint32 reg8000;
static uint16 vrombase;
static bool fourscreen;

static void map_write(uint32 address, uint8 value)
{
    switch (address & 0xE001)
    {
    case 0x8000:
        reg8000 = value;
        vrombase = (value & 0x80) ? 0x1000 : 0x0000;
        mmc_bankrom(8, (value & 0x40) ? 0x8000 : 0xC000, FIXED_BANK_LO);
        break;

    case 0x8001:
        switch (reg8000 & 0x07)
        {
        case 0:
            value &= 0xFE;
            mmc_bankvrom(1, vrombase ^ 0x0000, value);
            mmc_bankvrom(1, vrombase ^ 0x0400, value + 1);
            break;

        case 1:
            value &= 0xFE;
            mmc_bankvrom(1, vrombase ^ 0x0800, value);
            mmc_bankvrom(1, vrombase ^ 0x0C00, value + 1);
            break;

        case 2:
            mmc_bankvrom(1, vrombase ^ 0x1000, value);
            break;

        case 3:
            mmc_bankvrom(1, vrombase ^ 0x1400, value);
            break;

        case 4:
            mmc_bankvrom(1, vrombase ^ 0x1800, value);
            break;

        case 5:
            mmc_bankvrom(1, vrombase ^ 0x1C00, value);
            break;

        case 6:
            mmc_bankrom(8, (reg8000 & 0x40) ? 0xC000 : 0x8000, prg_bank(value));
            break;

        case 7:
            mmc_bankrom(8, 0xA000, prg_bank(value));
            break;
        }
        break;

    case 0xA000:
        if (fourscreen)
            ppu_setmirroring(PPU_MIRROR_FOUR);
        else if (value & 1)
            ppu_setmirroring(PPU_MIRROR_HORI);
        else
            ppu_setmirroring(PPU_MIRROR_VERT);
        break;

    case 0xA001:
        break;

    case 0xC000:
        irq.latch = value;
        break;

    case 0xC001:
        irq.counter = 0;
        break;

    case 0xE000:
        irq.enabled = false;
        break;

    case 0xE001:
        irq.enabled = true;
        break;

    default:
        MESSAGE_DEBUG("map198: unhandled write: address=%p, value=0x%x\n", (void *)address, value);
        break;
    }
}

static void map_hblank(nes_t *nes)
{
    if (nes->scanline > 240 || !ppu_enabled())
        return;
    if (irq.counter == 0)
        irq.counter = irq.latch;
    else
        irq.counter--;
    if (irq.enabled && irq.counter == 0)
        nes6502_irq();
}

static void map_getstate(uint8 *state)
{
    state[0] = irq.counter;
    state[1] = irq.latch;
    state[2] = irq.enabled;
    state[3] = reg8000;
}

static void map_setstate(uint8 *state)
{
    irq.counter = state[0];
    irq.latch = state[1];
    irq.enabled = state[2];
    map_write(0x8000, state[3]);
}

static void map_init(rom_t *cart)
{
    irq.enabled = irq.counter = irq.latch = 0;
    reg8000 = vrombase = 0;
    fourscreen = cart->fourscreen;

    /* This 1MiB variant keeps the MMC3 fixed banks at the ROM tail. */
    mmc_bankrom(8, 0xC000, FIXED_BANK_LO);
    mmc_bankrom(8, 0xE000, FIXED_BANK_HI);

    /* Mapper 198 has 4 KiB of extra WRAM at $5000-$5FFF. */
    memset(extra_wram, 0, sizeof(extra_wram));
    mem_setpage(0x5000 >> MEM_PAGESHIFT, extra_wram);
    mem_setpage(0x5800 >> MEM_PAGESHIFT, extra_wram + MEM_PAGESIZE);
}

mapintf_t map198_intf =
{
    .number     = 198,
    .name       = "MMC3-198",
    .init       = map_init,
    .vblank     = NULL,
    .hblank     = map_hblank,
    .get_state  = map_getstate,
    .set_state  = map_setstate,
    .mem_read   = {},
    .mem_write  = {
        { 0x8000, 0xFFFF, map_write }
    },
};
