#include "rg_system.h"
#include "es8311.h"
#include <inttypes.h>

#ifdef RG_AUDIO_CODEC_ES8311

#include <driver/gpio.h>

// 参考 xiaozhi-esp32 的 es8311.c，MCLK = 采样率 * 256，ESP32-S3 提供 MCLK
typedef struct
{
    uint32_t mclk, rate;
    uint8_t pre_div, pre_multi, adc_div, dac_div;
    uint8_t fs_mode, lrck_h, lrck_l, bclk_div, adc_osr, dac_osr;
} es8311_coeff_t;

static const es8311_coeff_t es8311_coeffs[] = {
    {5644800, 22050, 1, 1, 1, 1, 0, 0x00, 0xff, 0x04, 0x10, 0x10},
    {6144000, 24000, 1, 1, 1, 1, 0, 0x00, 0xff, 0x04, 0x10, 0x10},
    {8192000, 32000, 1, 1, 1, 1, 0, 0x00, 0xff, 0x04, 0x10, 0x10},
    {11289600, 44100, 1, 1, 1, 1, 0, 0x00, 0xff, 0x04, 0x10, 0x10},
    {12288000, 48000, 1, 1, 1, 1, 0, 0x00, 0xff, 0x04, 0x10, 0x10},
};

// 尝试多个 I2C 地址（ES8311 AD0/AD1 决定：0x30/0x31/0x32/0x33）
static uint8_t es8311_addr = RG_ES8311_ADDR;

static bool w(uint8_t addr, uint8_t reg, uint8_t value)
{
    return rg_i2c_write_byte(addr, reg, value);
}

static int r(uint8_t addr, uint8_t reg)
{
    return rg_i2c_read_byte(addr, reg);
}

// 扫描 ES8311 地址（扫描更宽范围：0x18-0x3F，参考 xiaozhi 扫描 0x18 和 0x30）
static bool es8311_detect_addr(void)
{
    // 优先尝试已知可能地址（参考 xiaozhi：0x18 和 0x30）
    static const uint8_t priority_addrs[] = {0x18, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37};
    
    for (size_t i = 0; i < RG_COUNT(priority_addrs); ++i)
    {
        uint8_t addr = priority_addrs[i];
        // 尝试读取寄存器 0x00（Reset 寄存器），重试 5 次
        for (int retry = 0; retry < 5; ++retry)
        {
            int regv = rg_i2c_read_byte(addr, 0x00);
            if (regv >= 0)
            {
                es8311_addr = addr;
                RG_LOGI("ES8311 detected at addr 0x%02X (read reg 0x00 = 0x%02X)", addr, regv);
                return true;
            }
            rg_task_delay(20);
        }
    }
    
    // 如果优先地址都失败，扫描更宽范围
    for (uint8_t addr = 0x18; addr <= 0x3F; ++addr)
    {
        bool skip = false;
        for (size_t i = 0; i < RG_COUNT(priority_addrs); ++i)
        {
            if (priority_addrs[i] == addr) { skip = true; break; }
        }
        if (skip) continue;
        
        for (int retry = 0; retry < 3; ++retry)
        {
            int regv = rg_i2c_read_byte(addr, 0x00);
            if (regv >= 0)
            {
                es8311_addr = addr;
                RG_LOGI("ES8311 detected at addr 0x%02X (read reg 0x00 = 0x%02X)", addr, regv);
                return true;
            }
            rg_task_delay(10);
        }
    }
    RG_LOGE("ES8311 not found on I2C bus (scanned 0x18-0x3F)");
    return false;
}

static bool es8311_config_sample(int sample_rate)
{
    const es8311_coeff_t *c = NULL;
    uint32_t mclk = sample_rate * 256;

    for (size_t i = 0; i < RG_COUNT(es8311_coeffs); ++i)
    {
        if (es8311_coeffs[i].rate == sample_rate && es8311_coeffs[i].mclk == mclk)
        {
            c = &es8311_coeffs[i];
            break;
        }
    }
    if (!c)
    {
        RG_LOGW("ES8311: unsupported sample rate %" PRIu32 " (MCLK %" PRIu32 ")", (uint32_t)sample_rate, mclk);
        return false;
    }

    int regv = r(es8311_addr, 0x02);
    if (regv < 0) return false;
    regv = (regv & 0x07) | ((c->pre_div - 1) << 5);
    switch (c->pre_multi)
    {
    case 1: regv |= 0 << 3; break;
    case 2: regv |= 1 << 3; break;
    case 4: regv |= 2 << 3; break;
    case 8: regv |= 3 << 3; break;
    }
    if (!w(es8311_addr, 0x02, regv)) return false;

    if (!w(es8311_addr, 0x05, ((c->adc_div - 1) << 4) | ((c->dac_div - 1) << 0))) return false;

    regv = r(es8311_addr, 0x03);
    if (regv < 0) return false;
    regv = (regv & 0x80) | (c->fs_mode << 6) | (c->adc_osr << 0);
    if (!w(es8311_addr, 0x03, regv)) return false;

    regv = r(es8311_addr, 0x04);
    if (regv < 0) return false;
    regv = (regv & 0x80) | (c->dac_osr << 0);
    if (!w(es8311_addr, 0x04, regv)) return false;

    regv = r(es8311_addr, 0x07);
    if (regv < 0) return false;
    if (!w(es8311_addr, 0x07, (regv & 0xC0) | (c->lrck_h << 0))) return false;

    if (!w(es8311_addr, 0x08, c->lrck_l)) return false;

    regv = r(es8311_addr, 0x06);
    if (regv < 0) return false;
    regv = (regv & 0xE0) | (c->bclk_div < 19 ? c->bclk_div - 1 : c->bclk_div);
    return w(es8311_addr, 0x06, regv);
}

bool rg_es8311_set_sample_rate(int sample_rate)
{
    return es8311_config_sample(sample_rate);
}

bool rg_es8311_set_volume(int volume)
{
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    return w(es8311_addr, 0x32, volume * 0xB0 / 100);
}

bool rg_es8311_set_mute(bool mute)
{
    int regv = r(es8311_addr, 0x31);
    if (regv < 0) return false;
    regv &= 0x9F;
    return w(es8311_addr, 0x31, mute ? (regv | 0x60) : regv);
}

bool rg_es8311_init(int sample_rate)
{
    // 上电后等待 ES8311 稳定（参考 xiaozhi：先拉高供电使能，再延时）
    rg_task_delay(200);

    // 1. 先尝试用常用地址做软复位（参考 xiaozhi ResetCodec: 写 0x1F 到 0x00，延时 5ms）
    //    先尝试 0x30 和 0x18（xiaozhi 扫描到的地址）
    for (uint8_t addr = 0x18; addr <= 0x33; ++addr)
    {
        if (w(addr, 0x00, 0x1F)) {
            RG_LOGI("ES8311 soft reset attempted at addr 0x%02X", addr);
        }
    }
    rg_task_delay(10);

    // 2. 扫描真实 I2C 地址
    if (!es8311_detect_addr()) return false;

    // 3. 再次复位确保状态干净（参考 xiaozhi: 写 0x1F 到 0x00，延时 5ms）
    if (!w(es8311_addr, 0x00, 0x1F)) return false;
    rg_task_delay(10);

    // 4. 软件复位
    if (!w(es8311_addr, 0x0D, 0xFA)) return false;
    rg_task_delay(10);

    // 5. 增强 I2C 抗干扰，写两次
    w(es8311_addr, 0x44, 0x08);
    w(es8311_addr, 0x44, 0x08);
    rg_task_delay(10);

    // 6. 基础配置（参考 xiaozhi es8311_open，use_mclk=true）
    if (!w(es8311_addr, 0x01, 0x30)) return false;
    if (!w(es8311_addr, 0x02, 0x00)) return false;
    if (!w(es8311_addr, 0x03, 0x10)) return false;
    if (!w(es8311_addr, 0x16, 0x24)) return false;
    if (!w(es8311_addr, 0x04, 0x10)) return false;
    if (!w(es8311_addr, 0x05, 0x00)) return false;
    if (!w(es8311_addr, 0x0B, 0x00)) return false;
    if (!w(es8311_addr, 0x0C, 0x00)) return false;
    if (!w(es8311_addr, 0x10, 0x1F)) return false;
    if (!w(es8311_addr, 0x11, 0x7F)) return false;
    if (!w(es8311_addr, 0x00, 0x80)) return false;

    // 7. 设置从模式 + 使用 ESP32 的 MCLK（use_mclk=true -> bit7=0）
    int regv = r(es8311_addr, 0x00);
    if (regv < 0) return false;
    if (!w(es8311_addr, 0x00, (regv & 0xBF) | 0x00)) return false; // 从模式，用外部 MCLK (bit7=0)

    // CLK_MANAGER_REG01: bit7=0 (use MCLK), bit6=0 (MCLK 不反相), bits3-0=0xF (clocks on)
    if (!w(es8311_addr, 0x01, 0x3F)) return false;

    // CLK_MANAGER_REG06: SCLK 不反相
    regv = r(es8311_addr, 0x06);
    if (regv < 0) return false;
    if (!w(es8311_addr, 0x06, regv & ~0x20)) return false;

    if (!w(es8311_addr, 0x13, 0x10)) return false;
    if (!w(es8311_addr, 0x1B, 0x0A)) return false;
    if (!w(es8311_addr, 0x1C, 0x6A)) return false;
    // GPIO_REG44: 0x58 = 启用内部参考 (no_dac_ref=false)
    if (!w(es8311_addr, 0x44, 0x58)) return false;

    // 8. 启动 DAC/ADC（参考 xiaozhi es8311_start）
    if (!w(es8311_addr, 0x17, 0xBF)) return false;  // ADC_REG17
    if (!w(es8311_addr, 0x0E, 0x02)) return false;  // SYSTEM_REG0E
    if (!w(es8311_addr, 0x12, 0x00)) return false;  // SYSTEM_REG12 (DAC mode)
    if (!w(es8311_addr, 0x14, 0x1A)) return false;  // SYSTEM_REG14
    if (!w(es8311_addr, 0x0D, 0x01)) return false;  // SYSTEM_REG0D
    if (!w(es8311_addr, 0x15, 0x40)) return false;  // ADC_REG15
    if (!w(es8311_addr, 0x37, 0x08)) return false;  // DAC_REG37
    if (!w(es8311_addr, 0x45, 0x00)) return false;  // GP_REG45

    // 9. I2S 格式：16bit, I2S normal (SDPIN/SDPOUT)
    // esp_codec_dev: 16-bit sets bits 3-2 (0x0C), 24-bit clears 0x1C, 32-bit sets 0x10
    if (!w(es8311_addr, 0x09, 0x0C)) return false;  // DAC: I2S 16bit
    if (!w(es8311_addr, 0x0A, 0x0C)) return false;  // ADC: I2S 16bit

#ifdef RG_GPIO_SND_AMP_ENABLE
    gpio_set_direction(RG_GPIO_SND_AMP_ENABLE, GPIO_MODE_OUTPUT);
    gpio_set_level(RG_GPIO_SND_AMP_ENABLE, 1);
#endif

    rg_es8311_set_volume(70);
    return es8311_config_sample(sample_rate);
}

#endif // RG_AUDIO_CODEC_ES8311

// 存根实现：当未定义 RG_AUDIO_CODEC_ES8311 时提供空实现，避免链接错误
#ifndef RG_AUDIO_CODEC_ES8311
bool rg_es8311_init(int sample_rate) { (void)sample_rate; return false; }
bool rg_es8311_set_sample_rate(int sample_rate) { (void)sample_rate; return false; }
bool rg_es8311_set_volume(int volume) { (void)volume; return false; }
bool rg_es8311_set_mute(bool mute) { (void)mute; return false; }
#endif
