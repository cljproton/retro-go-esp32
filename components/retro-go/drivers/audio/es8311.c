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

static bool w(uint8_t reg, uint8_t value)
{
    return rg_i2c_write_byte(RG_ES8311_ADDR, reg, value);
}

static int r(uint8_t reg)
{
    return rg_i2c_read_byte(RG_ES8311_ADDR, reg);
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

    int regv = r(0x02);
    if (regv < 0) return false;
    regv = (regv & 0x07) | ((c->pre_div - 1) << 5);
    switch (c->pre_multi)
    {
    case 1: regv |= 0 << 3; break;
    case 2: regv |= 1 << 3; break;
    case 4: regv |= 2 << 3; break;
    case 8: regv |= 3 << 3; break;
    }
    if (!w(0x02, regv)) return false;

    if (!w(0x05, ((c->adc_div - 1) << 4) | ((c->dac_div - 1) << 0))) return false;

    regv = r(0x03);
    if (regv < 0) return false;
    regv = (regv & 0x80) | (c->fs_mode << 6) | (c->adc_osr << 0);
    if (!w(0x03, regv)) return false;

    regv = r(0x04);
    if (regv < 0) return false;
    regv = (regv & 0x80) | (c->dac_osr << 0);
    if (!w(0x04, regv)) return false;

    regv = r(0x07);
    if (regv < 0) return false;
    if (!w(0x07, (regv & 0xC0) | (c->lrck_h << 0))) return false;

    if (!w(0x08, c->lrck_l)) return false;

    regv = r(0x06);
    if (regv < 0) return false;
    regv = (regv & 0xE0) | (c->bclk_div < 19 ? c->bclk_div - 1 : c->bclk_div);
    return w(0x06, regv);
}

bool rg_es8311_set_sample_rate(int sample_rate)
{
    return es8311_config_sample(sample_rate);
}

bool rg_es8311_set_volume(int volume)
{
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    return w(0x32, volume * 0xB0 / 100);
}

bool rg_es8311_set_mute(bool mute)
{
    int regv = r(0x31);
    if (regv < 0) return false;
    regv &= 0x9F;
    return w(0x31, mute ? (regv | 0x60) : regv);
}

bool rg_es8311_init(int sample_rate)
{
    // 软件复位
    if (!w(0x0D, 0xFA)) return false;

    // 增强 I2C 抗干扰，芯片首次写入可能失败，写两次
    w(0x44, 0x08);
    w(0x44, 0x08);

    // 基础配置（来自 es8311_open）
    if (!w(0x01, 0x30)) return false;
    if (!w(0x02, 0x00)) return false;
    if (!w(0x03, 0x10)) return false;
    if (!w(0x16, 0x24)) return false;
    if (!w(0x04, 0x10)) return false;
    if (!w(0x05, 0x00)) return false;
    if (!w(0x0B, 0x00)) return false;
    if (!w(0x0C, 0x00)) return false;
    if (!w(0x10, 0x1F)) return false;
    if (!w(0x11, 0x7F)) return false;
    if (!w(0x00, 0x80)) return false;

    int regv = r(0x00);
    if (regv < 0) return false;
    if (!w(0x00, regv & 0xBF)) return false; // 从模式

    if (!w(0x01, 0x3F)) return false;        // 使用外部 MCLK
    regv = r(0x06);
    if (regv < 0) return false;
    if (!w(0x06, regv & ~0x20)) return false;

    if (!w(0x13, 0x10)) return false;
    if (!w(0x1B, 0x0A)) return false;
    if (!w(0x1C, 0x6A)) return false;
    if (!w(0x44, 0x58)) return false;

    // 启动 DAC
    if (!w(0x00, 0x80)) return false;
    if (!w(0x01, 0x3F)) return false;
    if (!w(0x09, 0x00)) return false;        // DAC: I2S 16bit 从模式
    if (!w(0x0A, 0x00)) return false;        // ADC: I2S 16bit 从模式
    if (!w(0x17, 0xBF)) return false;
    if (!w(0x0E, 0x02)) return false;
    if (!w(0x12, 0x00)) return false;
    if (!w(0x14, 0x1A)) return false;
    if (!w(0x0D, 0x01)) return false;
    if (!w(0x15, 0x40)) return false;
    if (!w(0x37, 0x08)) return false;
    if (!w(0x45, 0x00)) return false;

#ifdef RG_GPIO_SND_AMP_ENABLE
    gpio_set_direction(RG_GPIO_SND_AMP_ENABLE, GPIO_MODE_OUTPUT);
    gpio_set_level(RG_GPIO_SND_AMP_ENABLE, 1);
#endif

// 存根实现：当未定义 RG_AUDIO_CODEC_ES8311 时提供空实现，避免链接错误
#ifndef RG_AUDIO_CODEC_ES8311
bool rg_es8311_init(int sample_rate) { (void)sample_rate; return false; }
bool rg_es8311_set_sample_rate(int sample_rate) { (void)sample_rate; return false; }
bool rg_es8311_set_volume(int volume) { (void)volume; return false; }
bool rg_es8311_set_mute(bool mute) { (void)mute; return false; }
#endif

    rg_es8311_set_volume(70);
    return es8311_config_sample(sample_rate);
}

#endif

// 存根实现：当未定义 RG_AUDIO_CODEC_ES8311 时提供空实现，避免链接错误
#ifndef RG_AUDIO_CODEC_ES8311
bool rg_es8311_init(int sample_rate) { (void)sample_rate; return false; }
bool rg_es8311_set_sample_rate(int sample_rate) { (void)sample_rate; return false; }
bool rg_es8311_set_volume(int volume) { (void)volume; return false; }
bool rg_es8311_set_mute(bool mute) { (void)mute; return false; }
#endif
