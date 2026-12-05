/*
** Nofrendo (c) 1998-2000 Matthew Conte (matt@conte.com)
**
**
** This program is free software; you can redistribute it and/or
** modify it under the terms of version 2 of the GNU Library General
** Public License as published by the Free Software Foundation.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
** Library General Public License for more details.  To obtain a
** copy of the GNU Library General Public License, write to the Free
** Software Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
**
** Any permitted reproduction of these routines, in whole or in part,
** must bear this legend.
**
**
** map004.c: MMC3 mapper interface
**
*/

#include "nes/nes.h"

static struct
{
    uint8 counter;
    uint8 latch;
    uint8 enabled;
} irq;

static uint32 reg8000;
static uint16 vrombase;
static bool fourscreen;
static bool waixing_mirror;
static int m4_mapper;

/*
 * Mapper 176 (FK23C / FS005 / Waixing) - per nesdev wiki INES_Mapper_176
 * https://www.nesdev.org/wiki/INES_Mapper_176
 * Submapper 2 (FS005): $5000-$5003, $A001 RAM config, MMC3 regs at $8000/$8001
 */

static bool  is176;
static rom_t *cart176;
/* FS005 / Submapper 2 (FK23C) - aligned with Mesen2 Fk23C */
static uint8 m176_prgBankingMode;
static uint8 m176_outerChrBankSize;
static bool  m176_selectChrRam;
static bool  m176_mmc3ChrMode;
static bool  m176_cnromChrMode;
static uint16 m176_prgBaseBits;
static uint8  m176_chrBaseBits;
static bool  m176_extendedMmc3Mode;
static uint8  m176_wramBankSelect;
static bool  m176_ramInFirstChrBank;
static bool  m176_allowSingleScreenMirroring;
static bool  m176_fk23RegistersEnabled;
static bool  m176_wramConfigEnabled;
static bool  m176_wramEnabled;
static bool  m176_wramWriteProtected;
static bool  m176_invertPrgA14;
static bool  m176_invertChrA12;
static uint8  m176_currentRegister;
static uint8  m176_mirroringReg;
static uint8  m176_cnromChrReg;
static uint8  m176_mmc3Regs[12];

static void m176_update_pages(void)
{
    if (!cart176 || !cart176->prg_ram) return;

    if (m176_wramConfigEnabled) {
        uint8 bank = m176_wramBankSelect & 0x03;
        uint8 next = (bank + 1) & 0x03;
        if (cart176->prg_ram_banks >= 4) {
            uint8 *w0 = cart176->prg_ram + bank * 0x2000;
            uint8 *w1 = cart176->prg_ram + next * 0x2000;
            mem_setpage(0x6000 >> MEM_PAGESHIFT, w0);
            mem_setpage(0x6800 >> MEM_PAGESHIFT, w0 + 0x800);
            mem_setpage(0x7000 >> MEM_PAGESHIFT, w0 + 0x1000);
            mem_setpage(0x7800 >> MEM_PAGESHIFT, w0 + 0x1800);
            if (m176_fk23RegistersEnabled) {
                mem_setpage(0x5000 >> MEM_PAGESHIFT, MEM_PAGE_NOT_MAPPED);
                mem_setpage(0x5800 >> MEM_PAGESHIFT, MEM_PAGE_NOT_MAPPED);
            } else {
                /* $5000-$5FFF = second 4KB of next WRAM bank */
                mem_setpage(0x5000 >> MEM_PAGESHIFT, w1 + 0x1000);
                mem_setpage(0x5800 >> MEM_PAGESHIFT, w1 + 0x1800);
            }
        }
    } else {
        /* Normal WRAM at $6000-$7FFF */
        uint8 *w0 = cart176->prg_ram;
        if (m176_wramEnabled && w0) {
            mem_setpage(0x6000 >> MEM_PAGESHIFT, w0);
            mem_setpage(0x6800 >> MEM_PAGESHIFT, w0 + 0x800);
            mem_setpage(0x7000 >> MEM_PAGESHIFT, w0 + 0x1000);
            mem_setpage(0x7800 >> MEM_PAGESHIFT, w0 + 0x1800);
        } else {
            mem_setpage(0x6000 >> MEM_PAGESHIFT, MEM_PAGE_NOT_MAPPED);
            mem_setpage(0x6800 >> MEM_PAGESHIFT, MEM_PAGE_NOT_MAPPED);
            mem_setpage(0x7000 >> MEM_PAGESHIFT, MEM_PAGE_NOT_MAPPED);
            mem_setpage(0x7800 >> MEM_PAGESHIFT, MEM_PAGE_NOT_MAPPED);
        }
        mem_setpage(0x5000 >> MEM_PAGESHIFT, MEM_PAGE_NOT_MAPPED);
        mem_setpage(0x5800 >> MEM_PAGESHIFT, MEM_PAGE_NOT_MAPPED);
    }
}

static inline uint8 *m176_chr_type(uint16 page)
{
    /* Mesen2: useChrRam when !HasChrRom() || (selectChrRam&&chrRam) || (wramConfigEnabled&&ramInFirstChrBank&&page<=7) */
    if (cart176->chr_rom_banks == 0) return CHR_RAM;
    if (m176_selectChrRam && cart176->chr_ram_banks > 0) return CHR_RAM;
    if (m176_wramConfigEnabled && m176_ramInFirstChrBank && page <= 7 && cart176->chr_ram_banks > 0) return CHR_RAM;
    return CHR_ROM;
}

static void m176_select_chr(uint16 slot, uint16 page)
{
    mmc_bankchr(1, slot * 0x400, page, m176_chr_type(page));
}

static void m176_update_chr(void)
{
    static int logc = 0;
    uint16 pages[8];
    if (!m176_mmc3ChrMode) {
        /* CNROM/NROM CHR mode */
        uint16 innerMask = m176_cnromChrMode ? (m176_outerChrBankSize ? 1 : 3) : 0;
        for (int i = 0; i < 8; i++) {
            uint16 page = (((m176_cnromChrReg & innerMask) | (uint16)m176_chrBaseBits) << 3) + i;
            pages[i] = page; m176_select_chr(i, page);
        }
    } else {
        uint8 swap = m176_invertChrA12 ? 0x04 : 0;
        if (m176_extendedMmc3Mode) {
            uint16 outer = ((uint16)m176_chrBaseBits << 3);
            pages[0 ^ swap] = (uint16)m176_mmc3Regs[0] | outer;
            pages[1 ^ swap] = (uint16)m176_mmc3Regs[10] | outer;
            pages[2 ^ swap] = (uint16)m176_mmc3Regs[1] | outer;
            pages[3 ^ swap] = (uint16)m176_mmc3Regs[11] | outer;
            pages[4 ^ swap] = (uint16)m176_mmc3Regs[2] | outer;
            pages[5 ^ swap] = (uint16)m176_mmc3Regs[3] | outer;
            pages[6 ^ swap] = (uint16)m176_mmc3Regs[4] | outer;
            pages[7 ^ swap] = (uint16)m176_mmc3Regs[5] | outer;
            for (int i=0;i<8;i++) m176_select_chr(i, pages[i]);
        } else {
            uint8 innerMask = m176_outerChrBankSize ? 0x7F : 0xFF;
            uint16 outer = (((uint16)m176_chrBaseBits << 3) & ~innerMask);
            pages[0 ^ swap] = (((uint16)m176_mmc3Regs[0] & 0xFE) & innerMask) | outer;
            pages[1 ^ swap] = (((uint16)m176_mmc3Regs[0] | 0x01) & innerMask) | outer;
            pages[2 ^ swap] = (((uint16)m176_mmc3Regs[1] & 0xFE) & innerMask) | outer;
            pages[3 ^ swap] = (((uint16)m176_mmc3Regs[1] | 0x01) & innerMask) | outer;
            pages[4 ^ swap] = ((uint16)m176_mmc3Regs[2] & innerMask) | outer;
            pages[5 ^ swap] = ((uint16)m176_mmc3Regs[3] & innerMask) | outer;
            pages[6 ^ swap] = ((uint16)m176_mmc3Regs[4] & innerMask) | outer;
            pages[7 ^ swap] = ((uint16)m176_mmc3Regs[5] & innerMask) | outer;
            for (int i=0;i<8;i++) m176_select_chr(i, pages[i]);
        }
    }
    if (logc < 4) {
        logc++;
        MESSAGE_INFO("M176 CHR mmc3=%d ext=%d inv=%d base=%02X outer=%d pages=%02X %02X %02X %02X %02X %02X %02X %02X\n",
            m176_mmc3ChrMode, m176_extendedMmc3Mode, m176_invertChrA12, m176_chrBaseBits, m176_outerChrBankSize,
            pages[0],pages[1],pages[2],pages[3],pages[4],pages[5],pages[6],pages[7]);
    }
}

static void m176_update_prg(void)
{
    switch (m176_prgBankingMode) {
    case 0:
    case 1:
    case 2:
        if (m176_extendedMmc3Mode) {
            uint8 swap = m176_invertPrgA14 ? 2 : 0;
            uint16 outer = (m176_prgBaseBits << 1);
            mmc_bankprg(8, 0x8000 ^ (swap << 12), outer | m176_mmc3Regs[6], PRG_ROM);
            mmc_bankprg(8, 0xA000,                  outer | m176_mmc3Regs[7], PRG_ROM);
            mmc_bankprg(8, 0xC000 ^ (swap << 12),   outer | m176_mmc3Regs[8], PRG_ROM);
            mmc_bankprg(8, 0xE000,                  outer | m176_mmc3Regs[9], PRG_ROM);
        } else {
            uint8 swap = m176_invertPrgA14 ? 2 : 0;
            uint8 innerMask = 0x3F >> m176_prgBankingMode;
            uint16 outer = (m176_prgBaseBits << 1) & ~innerMask;
            mmc_bankprg(8, 0x8000 ^ (swap << 12), outer | (m176_mmc3Regs[6] & innerMask), PRG_ROM);
            mmc_bankprg(8, 0xA000,                  outer | (m176_mmc3Regs[7] & innerMask), PRG_ROM);
            mmc_bankprg(8, 0xC000 ^ (swap << 12),   outer | (0xFE & innerMask),              PRG_ROM);
            mmc_bankprg(8, 0xE000,                  outer | (0xFF & innerMask),              PRG_ROM);
        }
        break;
    case 3:
        mmc_bankrom(16, 0x8000, m176_prgBaseBits);
        mmc_bankrom(16, 0xC000, m176_prgBaseBits);
        break;
    case 4:
        mmc_bankrom(32, 0x8000, (m176_prgBaseBits & 0xFFE) >> 1);
        break;
    default:
        break;
    }
}

static void m176_update_mirroring(void)
{
    uint8 m = m176_mirroringReg & (m176_allowSingleScreenMirroring ? 0x03 : 0x01);
    if (fourscreen) ppu_setmirroring(PPU_MIRROR_FOUR);
    else if (m == 0) ppu_setmirroring(PPU_MIRROR_VERT);
    else if (m == 1) ppu_setmirroring(PPU_MIRROR_HORI);
    else if (m == 2) ppu_setmirroring(PPU_MIRROR_SCR0);
    else ppu_setmirroring(PPU_MIRROR_SCR1);
}

static void m176_sync(void)
{
    m176_update_prg();
    m176_update_chr();
    m176_update_mirroring();
    m176_update_pages();
}

static void map176_write(uint32 address, uint8 value)
{
    if (!is176) return;
    static int logn = 0;

    if (address < 0x8000) {
        /* $5000-$5FFF: FK23C regs when enabled, else WRAM (upper 4KB of next bank) */
        if (m176_fk23RegistersEnabled || !m176_wramConfigEnabled) {
            if ((address & 0x5010) != 0x5010) return;
            if (false) { logn++; MESSAGE_INFO("M176 reg %04X=%02X (fk23=%d wcfg=%d)\n", (unsigned)address, value, m176_fk23RegistersEnabled, m176_wramConfigEnabled); }
            switch (address & 0x03) {
            case 0:
                m176_prgBankingMode = value & 0x07;
                m176_outerChrBankSize = (value & 0x10) >> 4;
                m176_selectChrRam = (value & 0x20) != 0;
                m176_mmc3ChrMode = (value & 0x40) == 0;
                m176_prgBaseBits = (m176_prgBaseBits & ~0x180) | ((value & 0x80) << 1) | ((value & 0x08) << 4);
                break;
            case 1:
                m176_prgBaseBits = (m176_prgBaseBits & ~0x7F) | (value & 0x7F);
                break;
            case 2:
                m176_prgBaseBits = (m176_prgBaseBits & ~0x200) | ((value & 0x40) << 3);
                m176_chrBaseBits = value;
                m176_cnromChrReg = 0;
                break;
            case 3:
                m176_extendedMmc3Mode = (value & 0x02) != 0;
                m176_cnromChrMode = (value & 0x44) != 0;
                break;
            }
            m176_sync();
        } else {
            /* FK23 regs disabled, $5000-$5FFF maps to second 4KB of WRAM bank (wramBankSelect+1) */
            if (cart176 && cart176->prg_ram && cart176->prg_ram_banks >= 4) {
                uint8 next = ((m176_wramBankSelect & 0x03) + 1) & 0x03;
                cart176->prg_ram[next * 0x2000 + 0x1000 + (address & 0x0FFF)] = value;
            }
        }
        return;
    }

    /* $8000-$FFFF */
    if (m176_cnromChrMode && (address <= 0x9FFF || address >= 0xC000)) {
        m176_cnromChrReg = value & 0x03;
        m176_update_chr();
    }

    switch (address & 0xE001) {
    case 0x8000:
        m176_invertPrgA14 = (value & 0x40) != 0;
        m176_invertChrA12 = (value & 0x80) != 0;
        m176_currentRegister = value & 0x0F;
        if (false) { logn++; MESSAGE_INFO("M176 8000=%02X cmd=%X invP=%d invC=%d ext=%d\n", value, m176_currentRegister, m176_invertPrgA14, m176_invertChrA12, m176_extendedMmc3Mode); }
        m176_sync();
        break;
    case 0x8001: {
        uint8 reg = m176_currentRegister & (m176_extendedMmc3Mode ? 0x0F : 0x07);
        if (false) { logn++; MESSAGE_INFO("M176 8001 reg%X=%02X ext=%d\n", reg, value, m176_extendedMmc3Mode); }
        if (reg < 12) {
            m176_mmc3Regs[reg] = value;
            m176_sync();
        }
        break;
    }
    case 0xA000:
        m176_mirroringReg = value & 0x03;
        m176_update_mirroring();
        break;
    case 0xA001:
        if (logn < 10) { logn++; MESSAGE_INFO("M176 A001=%02X\n", value); }
        if ((value & 0x20) == 0) value &= 0xC0;
        m176_wramBankSelect = value & 0x03;
        m176_ramInFirstChrBank = (value & 0x04) != 0;
        m176_allowSingleScreenMirroring = (value & 0x08) != 0;
        m176_wramConfigEnabled = (value & 0x20) != 0;
        m176_fk23RegistersEnabled = (value & 0x40) != 0;
        m176_wramWriteProtected = (value & 0x40) != 0;
        m176_wramEnabled = (value & 0x80) != 0;
        m176_sync();
        break;
    case 0xC000:
        irq.latch = value;
        break;
    case 0xC001:
        irq.counter = 0;
        irq.enabled = true;
        break;
    case 0xE000:
        irq.enabled = false;
        break;
    case 0xE001:
        irq.enabled = true;
        break;
    }
}

static uint8 map176_read(uint32 address)
{
    if (!is176) return 0xFF;
    if (address >= 0x5000 && address <= 0x5FFF) {
        if (m176_wramConfigEnabled && !m176_fk23RegistersEnabled) {
            if (cart176 && cart176->prg_ram && cart176->prg_ram_banks >= 4) {
                uint8 next = ((m176_wramBankSelect & 0x03) + 1) & 0x03;
                return cart176->prg_ram[next * 0x2000 + 0x1000 + (address & 0x0FFF)];
            }
        }
        return 0xFF;
    }
    return 0xFF;
}


static inline uint8 *m4_chr_base(int bank_1k)
{
    switch (m4_mapper) {
    case 74:
        return (bank_1k == 8 || bank_1k == 9) ? CHR_RAM : CHR_ROM;
    case 191:
    case 194:
        return (bank_1k <= 1) ? CHR_RAM : CHR_ROM;
    case 192:
        return (bank_1k >= 8 && bank_1k <= 11) ? CHR_RAM : CHR_ROM;
    case 195:
        return (bank_1k <= 3) ? CHR_RAM : CHR_ROM;
    default:
        return CHR_ANY;
    }
}

static inline void m4_bankvrom(int size, uint32 address, int bank)
{
    if (m4_mapper == 74 || m4_mapper == 191 || m4_mapper == 192 || m4_mapper == 194 || m4_mapper == 195) {
        /* route per 1KB bank */
        for (int i = 0; i < size; i++) {
            int b = bank + i;
            mmc_bankchr(1, address + i * 0x400, b, m4_chr_base(b));
        }
    } else {
        mmc_bankvrom(size, address, bank);
    }
}

static void map_write(uint32 address, uint8 value)
{
    switch (address & 0xE001)
    {
    case 0x8000:
        reg8000 = value;
        vrombase = (value & 0x80) ? 0x1000 : 0x0000;
        mmc_bankrom(8, (value & 0x40) ? 0x8000 : 0xC000, -2);
        break;

    case 0x8001:
        switch (reg8000 & 0x07)
        {
        case 0:
            value &= 0xFE;
            m4_bankvrom(1, vrombase ^ 0x0000, value);
            m4_bankvrom(1, vrombase ^ 0x0400, value + 1);
            break;
        case 1:
            value &= 0xFE;
            m4_bankvrom(1, vrombase ^ 0x0800, value);
            m4_bankvrom(1, vrombase ^ 0x0C00, value + 1);
            break;
        case 2:
            m4_bankvrom(1, vrombase ^ 0x1000, value);
            break;
        case 3:
            m4_bankvrom(1, vrombase ^ 0x1400, value);
            break;
        case 4:
            m4_bankvrom(1, vrombase ^ 0x1800, value);
            break;
        case 5:
            m4_bankvrom(1, vrombase ^ 0x1C00, value);
            break;
        case 6:
            mmc_bankrom(8, (reg8000 & 0x40) ? 0xC000 : 0x8000, value);
            break;
        case 7:
            mmc_bankrom(8, 0xA000, value);
            break;
        }
        break;

    case 0xA000:
        if (fourscreen)
            ppu_setmirroring(PPU_MIRROR_FOUR);
        else if (waixing_mirror && (value & 2))
            ppu_setmirroring((value & 1) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
        else if (value & 1)
            ppu_setmirroring(PPU_MIRROR_HORI);
        else
            ppu_setmirroring(PPU_MIRROR_VERT);
        break;

    case 0xA001:
        /* Save RAM enable / disable */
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
    }
}

static void map_hblank(nes_t *nes)
{
    if (nes->scanline > 240)
        return;

    if (!ppu_enabled())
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
    irq.counter =state[0];
    irq.latch = state[1];
    irq.enabled = state[2];
    map_write(0x8000, state[3]);
}

static void map_init(rom_t *cart)
{
    irq.enabled = irq.counter = irq.latch = 0;
    reg8000 = vrombase = 0;
    fourscreen = cart->fourscreen;
    m4_mapper = cart->mapper_number;
    waixing_mirror = (m4_mapper == 74 || m4_mapper == 191 || m4_mapper == 192 ||
                      m4_mapper == 194 || m4_mapper == 195);

    is176 = (cart->mapper_number == 176);
    cart176 = cart;

    if (is176)
    {
        /* FK23C/FS005 (submapper 2) - Mesen2 Fk23C aligned */
        uint8 *wram = realloc(cart->prg_ram, 0x8000);
        if (wram) {
            size_t oldsz = cart->prg_ram_banks * ROM_PRG_BANK_SIZE;
            if (oldsz < 0x8000) memset(wram + oldsz, 0, 0x8000 - oldsz);
            cart->prg_ram = wram;
            cart->prg_ram_banks = 4;
        }

        m176_prgBankingMode = 0;
        m176_outerChrBankSize = 0;
        m176_selectChrRam = false;
        m176_mmc3ChrMode = true;
        m176_cnromChrMode = false;
        m176_prgBaseBits = 0;
        m176_chrBaseBits = 0;
        m176_extendedMmc3Mode = false;
        m176_wramBankSelect = 0;
        m176_ramInFirstChrBank = false;
        m176_allowSingleScreenMirroring = false;
        m176_fk23RegistersEnabled = false;
        m176_wramConfigEnabled = false;
        m176_wramEnabled = true;  /* pragmatic default for FS005; A001/config will refine */
        m176_wramWriteProtected = false;
        m176_invertPrgA14 = false;
        m176_invertChrA12 = false;
        m176_currentRegister = 0;
        m176_mirroringReg = 0;
        m176_cnromChrReg = 0;
        const uint8 initv[12] = {0,2,4,5,6,7,0,1,0xFE,0xFF,0xFF,0xFF};
        for (int i = 0; i < 12; i++) m176_mmc3Regs[i] = initv[i];

        mmc_bankprg(8, 0x6000, 0, PRG_RAM);
        m176_sync();
        MESSAGE_INFO("MMC176/FK23C: enabled (wram=%dKB chr_ram=%dKB prg=%dKB)\n",
            cart->prg_ram_banks * 8, cart->chr_ram_banks * 8, cart->prg_rom_banks * 16);
    }

    // MMC3 variants with mixed CHR-ROM/RAM (Waixing boards)
    if (m4_mapper == 74 || m4_mapper == 191 || m4_mapper == 192 ||
        m4_mapper == 194 || m4_mapper == 195)
    {
        int ram_banks = (cart->mapper_number == 195 || cart->mapper_number == 192) ? 1 : 1; /* 8KB is enough */
        if (cart->chr_ram_banks < ram_banks) {
            cart->chr_ram = realloc(cart->chr_ram, 0x2000 * ram_banks);
            memset(cart->chr_ram, 0, 0x2000 * ram_banks);
            cart->chr_ram_banks = ram_banks;
        }
        MESSAGE_INFO("MMC3 mixed CHR: mapper=%d chr_rom=%dKB chr_ram=%dKB\n",
            m4_mapper, cart->chr_rom_banks * 8, cart->chr_ram_banks * 8);
        mmc_bankchr(8, 0x0000, 0, CHR_ANY);
    }
    // This is a very bad, and hopefully temporary, hack.
    else if (m4_mapper != 4)
    {
        if (cart->chr_rom_banks > 0)
        {
            MESSAGE_INFO("Using MMC3 variant, growing CHR-RAM to match CHR-ROM...\n");
            cart->chr_ram = realloc(cart->chr_ram, 0x2000 * cart->chr_rom_banks);
            cart->chr_ram_banks = cart->chr_rom_banks;
            // This will prevent re-triggering on reset as well as make CHR_ANY=>CHR_RAM
            cart->chr_rom_banks = 0;
        }
        // CHR-RAM 游戏（chr_rom_banks == 0）没有 chr_rom，跳过拷贝
        if (cart->chr_rom)
            memcpy(cart->chr_ram, cart->chr_rom, 0x2000 * cart->chr_ram_banks);
        mmc_bankchr(8, 0x0000, 0, CHR_RAM);
    }
}


mapintf_t map4_intf =
{
    .number     = 4,
    .name       = "MMC3",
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


mapintf_t map74_intf =
{
    .number     = 74,
    .name       = "MMC3-Alt",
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


mapintf_t map119_intf =
{
    .number     = 119,
    .name       = "MMC3-Alt",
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


mapintf_t map176_intf =
{
    .number     = 176,
    .name       = "FK23C/MMC3",
    .init       = map_init,
    .vblank     = NULL,
    .hblank     = map_hblank,
    .get_state  = map_getstate,
    .set_state  = map_setstate,
    .mem_read   = {
        { 0x5000, 0x5FFF, map176_read }
    },
    .mem_write  = {
        { 0x5000, 0x5FFF, map176_write },
        { 0x8000, 0xFFFF, map176_write },
        { 0xA001, 0xA001, map176_write }
    },
};


mapintf_t map191_intf =
{
    .number     = 191,
    .name       = "MMC3-Alt",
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


mapintf_t map192_intf =
{
    .number     = 192,
    .name       = "MMC3-Alt",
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


mapintf_t map194_intf =
{
    .number     = 194,
    .name       = "MMC3-Alt",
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


mapintf_t map195_intf =
{
    .number     = 195,
    .name       = "MMC3-Alt",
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
