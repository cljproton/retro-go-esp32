/*
** Nofrendo (c) 1998-2000 Matthew Conte (matt@conte.com)
**
** map246.c: Mapper 246 (Fong Shen Bang / C&E)
*/

#include "nes/nes.h"

static uint8 regs[8];
static rom_t *cart;

static void update_prg(void)
{
    mmc_bankrom(8, 0x8000, regs[0]);
    mmc_bankrom(8, 0xA000, regs[1]);
    mmc_bankrom(8, 0xC000, regs[2]);
    mmc_bankrom(8, 0xE000, regs[3]);
}

static void update_chr(void)
{
    mmc_bankvrom(2, 0x0000, regs[4]);
    mmc_bankvrom(2, 0x0800, regs[5]);
    mmc_bankvrom(2, 0x1000, regs[6]);
    mmc_bankvrom(2, 0x1800, regs[7]);
}

static uint8 read_ff(uint32 address)
{
    // $FFE4-FFE7, $FFEC-FFEF, $FFF4-$FFF7, $FFFC-$FFFF: PRG A17 forced high (as if $6003 | 0x10)
    if (address & 0x0004)
    {
        int banks = (cart->prg_rom_banks > 0) ? cart->prg_rom_banks : 1;
        int bank = (regs[3] | 0x10) % banks;
        return cart->prg_rom[bank * 0x2000 + (address & 0x1FFF)];
    }
    uint8 *page = mem_getpage(address >> MEM_PAGESHIFT);
    return page ? page[address & MEM_PAGEMASK] : 0xFF;
}

static void write_reg(uint32 address, uint8 value)
{
    if (address < 0x6000 || address > 0x6007)
        return;

    int reg = address & 7;
    regs[reg] = value;
    if (reg < 4)
        update_prg();
    else
        update_chr();
}

static void map_init(rom_t *_cart)
{
    cart = _cart;
    for (int i = 0; i < 8; ++i)
        regs[i] = 0;
    regs[3] = 0xFF; // power-on only

    mmc_bankrom(8, 0x8000, regs[0]);
    mmc_bankrom(8, 0xA000, regs[1]);
    mmc_bankrom(8, 0xC000, regs[2]);
    mmc_bankrom(8, 0xE000, regs[3]);
    mmc_bankvrom(2, 0x0000, regs[4]);
    mmc_bankvrom(2, 0x0800, regs[5]);
    mmc_bankvrom(2, 0x1000, regs[6]);
    mmc_bankvrom(2, 0x1800, regs[7]);
}

mapintf_t map246_intf =
{
    .number     = 246,
    .name       = "Fong Shen Bang",
    .init       = map_init,
    .vblank     = NULL,
    .hblank     = NULL,
    .get_state  = NULL,
    .set_state  = NULL,
    .mem_read   = {{0xFFE0, 0xFFFF, read_ff}},
    .mem_write  = {{0x6000, 0x6007, write_reg}},
};
