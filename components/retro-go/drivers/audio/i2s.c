#include "rg_system.h"
#include "rg_audio.h"

#if RG_AUDIO_USE_INT_DAC || RG_AUDIO_USE_EXT_DAC

#ifndef ESP_PLATFORM
#error "I2S support can only be built inside esp-idf!"
#elif !CONFIG_IDF_TARGET_ESP32 && RG_AUDIO_USE_INT_DAC
#error "Your chip has no DAC! Please set RG_AUDIO_USE_INT_DAC to 0 in your target file."
#endif

#include <driver/gpio.h>
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
#define RG_I2S_NEW_DRIVER 1
#include <driver/i2s_std.h>
#else
#include <driver/i2s.h>
#endif

#ifdef RG_AUDIO_CODEC_ES8311
#include "es8311.h"
#ifdef RG_I2S_NEW_DRIVER
#include "driver/i2c.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#endif
#endif

#ifdef RG_I2S_NEW_DRIVER
static i2s_chan_handle_t i2s_tx_handle;
static int i2s_sample_rate;
#ifdef RG_AUDIO_CODEC_ES8311
static esp_codec_dev_handle_t codec_dev;
#endif

static i2s_std_config_t i2s_get_std_config(int sample_rate)
{
    return (i2s_std_config_t){
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = GPIO_NUM_NC,
            .bclk = RG_GPIO_SND_I2S_BCK,
            .ws = RG_GPIO_SND_I2S_WS,
            .dout = RG_GPIO_SND_I2S_DATA,
#ifdef RG_GPIO_SND_I2S_DIN
            .din = RG_GPIO_SND_I2S_DIN,
#else
            .din = GPIO_NUM_NC,
#endif
        },
    };
}
#endif

#ifdef RG_GPIO_SND_AMP_ENABLE_INVERT
#define MUTE_ENABLE 1
#define MUTE_DISABLE 0
#else
#define MUTE_ENABLE 0
#define MUTE_DISABLE 1
#endif

// We can safely assume that no application will submit more than 640 audio frames per call to
// driver_submit (32000/50). Using a single large buffer risks blocking the call needlessly because
// some apps submit more than once per cycle or there could be occasional jitter (early submission).
#define DMA_BUFFER_COUNT 4
#define DMA_BUFFER_LEN 180

static struct {
    const char *last_error;
    int device;
    int volume;
    bool muted;
} state;

static void log_es8311_regs(void)
{
#ifdef RG_AUDIO_CODEC_ES8311
#ifdef RG_I2S_NEW_DRIVER
    if (!codec_dev) return;
    const int regs[] = {0x00, 0x01, 0x02, 0x09, 0x0A, 0x31, 0x32, 0x44, 0x45};
    for (size_t i = 0; i < RG_COUNT(regs); ++i)
    {
        int val = -1;
        int ret = esp_codec_dev_read_reg(codec_dev, regs[i], &val);
        RG_LOGI("ES8311 reg 0x%02X = 0x%02X (ret=%d)", regs[i], val & 0xFF, ret);
    }
#endif
#endif
}

static bool driver_init(int device, int sample_rate)
{
    state.last_error = NULL;
    state.device = device;

    if (state.device == 0)
    {
#ifdef RG_I2S_NEW_DRIVER
        state.last_error = "Internal DAC is not supported with IDF 6+";
        return false;
#else
    #if RG_AUDIO_USE_INT_DAC
        esp_err_t ret = i2s_driver_install(I2S_NUM_0, &(i2s_config_t){
            .mode = I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_DAC_BUILT_IN,
            .sample_rate = sample_rate,
            .bits_per_sample = 16,
            .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
            .communication_format = I2S_COMM_FORMAT_STAND_MSB,
            .intr_alloc_flags = 0, // ESP_INTR_FLAG_LEVEL1
            .dma_buf_count = DMA_BUFFER_COUNT,
            .dma_buf_len = DMA_BUFFER_LEN,
        }, 0, NULL);
        if (ret == ESP_OK)
            ret = i2s_set_dac_mode(RG_AUDIO_USE_INT_DAC);
        if (ret != ESP_OK)
            state.last_error = esp_err_to_name(ret);
    #else
        state.last_error = "This device does not support internal DAC mode!";
    #endif
#endif
    }
    else if (state.device == 1)
    {
#ifdef RG_AUDIO_CODEC_ES8311
#ifdef RG_I2S_NEW_DRIVER
        // ES8311 via esp_codec_dev (xiaozhi-aligned): ESP32 I2S master outputs MCLK/BCLK/WS
        i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
        chan_cfg.dma_desc_num = DMA_BUFFER_COUNT;
        chan_cfg.dma_frame_num = DMA_BUFFER_LEN;
        esp_err_t ret = i2s_new_channel(&chan_cfg, &i2s_tx_handle, NULL);
        if (ret == ESP_OK)
        {
            i2s_std_config_t std_cfg = i2s_get_std_config(sample_rate);
            std_cfg.gpio_cfg.mclk = RG_GPIO_SND_I2S_MCK;
            std_cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
            ret = i2s_channel_init_std_mode(i2s_tx_handle, &std_cfg);
            // Do not enable here: esp_codec_dev_open() will enable data_if and start MCLK before codec init.
        }
        if (ret != ESP_OK)
        {
            state.last_error = esp_err_to_name(ret);
            RG_LOGE("I2S init failed: %s", state.last_error);
            return false;
        }
        i2s_sample_rate = sample_rate;

        audio_codec_i2s_cfg_t i2s_cfg = {
            .port = I2S_NUM_0, // unused by esp_codec_dev when handles are provided on IDF5+
            .rx_handle = NULL,
            .tx_handle = i2s_tx_handle,
        };
        const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&i2s_cfg);
        if (!data_if)
        {
            state.last_error = "esp_codec_dev i2s data_if failed";
            RG_LOGE("%s", state.last_error);
            return false;
        }

        // rg_i2c uses legacy I2C driver on I2C_NUM_0; esp_codec_dev is configured with
        // CONFIG_CODEC_I2C_BACKWARD_COMPATIBLE=y to share the same port.
        audio_codec_i2c_cfg_t i2c_cfg = {
            .port = I2C_NUM_0,
            .addr = 0x30, // ES8311 8-bit I2C address (7-bit 0x18 << 1)
            .bus_handle = NULL,
        };
        const audio_codec_ctrl_if_t *ctrl_if = audio_codec_new_i2c_ctrl(&i2c_cfg);
        if (!ctrl_if)
        {
            state.last_error = "esp_codec_dev i2c ctrl_if failed";
            RG_LOGE("%s", state.last_error);
            return false;
        }

        const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();
        es8311_codec_cfg_t es_cfg = {
            .ctrl_if = ctrl_if,
            .gpio_if = gpio_if,
            .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
            .pa_pin = RG_GPIO_SND_AMP_ENABLE,
            .use_mclk = true,
            .digital_mic = false,
            .invert_mclk = false,
            .invert_sclk = false,
            .hw_gain = {
                .pa_voltage = 5.0,
                .codec_dac_voltage = 3.3,
            },
            .no_dac_ref = false,
            .mclk_div = 0,
        };
        const audio_codec_if_t *codec_if = es8311_codec_new(&es_cfg);
        if (!codec_if)
        {
            state.last_error = "es8311_codec_new failed";
            RG_LOGE("%s", state.last_error);
            return false;
        }

        esp_codec_dev_cfg_t dev_cfg = {
            .dev_type = ESP_CODEC_DEV_TYPE_OUT,
            .codec_if = codec_if,
            .data_if = data_if,
        };
        codec_dev = esp_codec_dev_new(&dev_cfg);
        if (!codec_dev)
        {
            state.last_error = "esp_codec_dev_new failed";
            RG_LOGE("%s", state.last_error);
            return false;
        }

        esp_codec_dev_sample_info_t fs = {
            .bits_per_sample = 16,
            .channel = 2,
            .channel_mask = 0,
            .sample_rate = (uint32_t)sample_rate,
            .mclk_multiple = 256,
        };
        int oret = esp_codec_dev_open(codec_dev, &fs);
        if (oret != ESP_CODEC_DEV_OK)
        {
            RG_LOGE("esp_codec_dev_open failed: %d", oret);
            state.last_error = "esp_codec_dev_open failed";
            return false;
        }
        esp_codec_dev_set_out_vol(codec_dev, 100);
        esp_codec_dev_set_out_mute(codec_dev, false);
        RG_LOGI("ES8311 ready via esp_codec_dev: addr=0x30(8bit), sr=%d, mclk=%d, pa=%d",
            sample_rate, RG_GPIO_SND_I2S_MCK, RG_GPIO_SND_AMP_ENABLE);
        log_es8311_regs();
#else
        // Legacy path kept for old IDF targets
        (void)sample_rate;
        state.last_error = "ES8311 requires IDF6+ new I2S driver";
        return false;
#endif
#else
#ifdef RG_I2S_NEW_DRIVER
        i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
        esp_err_t ret = i2s_new_channel(&chan_cfg, &i2s_tx_handle, NULL);
        if (ret == ESP_OK)
        {
            i2s_std_config_t std_cfg = i2s_get_std_config(sample_rate);
            if ((ret = i2s_channel_init_std_mode(i2s_tx_handle, &std_cfg)) == ESP_OK)
                ret = i2s_channel_enable(i2s_tx_handle);
        }
        if (ret == ESP_OK)
            i2s_sample_rate = sample_rate;
        else
            state.last_error = esp_err_to_name(ret);
#else
    #if RG_AUDIO_USE_EXT_DAC
        esp_err_t ret = i2s_driver_install(I2S_NUM_0, &(i2s_config_t){
            .mode = I2S_MODE_MASTER | I2S_MODE_TX,
            .sample_rate = sample_rate,
            .bits_per_sample = 16,
            .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
            .communication_format = I2S_COMM_FORMAT_STAND_I2S,
            .intr_alloc_flags = 0, // ESP_INTR_FLAG_LEVEL1
            .dma_buf_count = DMA_BUFFER_COUNT,
            .dma_buf_len = DMA_BUFFER_LEN,
        #if CONFIG_IDF_TARGET_ESP32
            .use_apll = true, // External DAC may care about accuracy
        #endif
        }, 0, NULL);
        if (ret == ESP_OK)
        {
            ret = i2s_set_pin(I2S_NUM_0, &(i2s_pin_config_t) {
                .mck_io_num = GPIO_NUM_NC,
                .bck_io_num = RG_GPIO_SND_I2S_BCK,
                .ws_io_num = RG_GPIO_SND_I2S_WS,
                .data_out_num = RG_GPIO_SND_I2S_DATA,
                .data_in_num = GPIO_NUM_NC
            });
        }
        if (ret != ESP_OK)
            state.last_error = esp_err_to_name(ret);
    #else
        state.last_error = "This device does not support external DAC mode!";
    #endif
#endif
#endif
    }
    #ifdef RG_GPIO_SND_AMP_ENABLE
#ifndef RG_AUDIO_CODEC_ES8311
    gpio_reset_pin(RG_GPIO_SND_AMP_ENABLE);
    gpio_set_level(RG_GPIO_SND_AMP_ENABLE, MUTE_ENABLE);
    gpio_set_direction(RG_GPIO_SND_AMP_ENABLE, GPIO_MODE_OUTPUT);
#endif
    #endif
    RG_LOGI("I2S init done: device=%d sr=%d muted=%d volume=%d err=%s",
        device, sample_rate, state.muted, state.volume, state.last_error ? state.last_error : "ok");
    return state.last_error == NULL;
}

static bool driver_set_sample_rates(int sampleRate)
{
#ifdef RG_AUDIO_CODEC_ES8311
#ifdef RG_I2S_NEW_DRIVER
    if (codec_dev)
    {
        esp_codec_dev_close(codec_dev);
        esp_codec_dev_sample_info_t fs = {
            .bits_per_sample = 16,
            .channel = 2,
            .channel_mask = 0,
            .sample_rate = (uint32_t)sampleRate,
            .mclk_multiple = 256,
        };
        if (esp_codec_dev_open(codec_dev, &fs) != ESP_CODEC_DEV_OK)
            return false;
        esp_codec_dev_set_out_vol(codec_dev, 100);
        esp_codec_dev_set_out_mute(codec_dev, state.muted);
        i2s_sample_rate = sampleRate;
        RG_LOGI("ES8311 sample rate changed: %d", sampleRate);
        return true;
    }
#endif
    return rg_es8311_set_sample_rate(sampleRate);
#else
#ifdef RG_I2S_NEW_DRIVER
    if (i2s_sample_rate == sampleRate)
        return true;
    if (i2s_tx_handle)
        i2s_channel_disable(i2s_tx_handle);
    i2s_std_config_t std_cfg = i2s_get_std_config(sampleRate);
    if (i2s_channel_init_std_mode(i2s_tx_handle, &std_cfg) != ESP_OK)
        return false;
    if (i2s_channel_enable(i2s_tx_handle) != ESP_OK)
        return false;
    i2s_sample_rate = sampleRate;
    return true;
#else
    return i2s_set_sample_rates(I2S_NUM_0, sampleRate) == ESP_OK;
#endif
#endif
}

static bool driver_deinit(void)
{
#ifdef RG_AUDIO_CODEC_ES8311
#ifdef RG_I2S_NEW_DRIVER
    if (codec_dev)
    {
        esp_codec_dev_close(codec_dev);
        // esp_codec_dev_delete not called to avoid leaking complex iface objects in this static driver; deinit is rare.
        codec_dev = NULL;
    }
#endif
#endif
#ifdef RG_I2S_NEW_DRIVER
    if (i2s_tx_handle)
    {
        i2s_channel_disable(i2s_tx_handle);
        i2s_del_channel(i2s_tx_handle);
        i2s_tx_handle = NULL;
    }
#else
    i2s_driver_uninstall(I2S_NUM_0);
#endif
    if (state.device == 0)
    {
    #if RG_AUDIO_USE_INT_DAC
        i2s_set_dac_mode(I2S_DAC_CHANNEL_DISABLE);
    #endif
    }
    else if (state.device == 1)
    {
    #if RG_AUDIO_USE_EXT_DAC
        gpio_reset_pin(RG_GPIO_SND_I2S_BCK);
        gpio_reset_pin(RG_GPIO_SND_I2S_DATA);
        gpio_reset_pin(RG_GPIO_SND_I2S_WS);
    #endif
    }
    #ifdef RG_GPIO_SND_AMP_ENABLE
    gpio_reset_pin(RG_GPIO_SND_AMP_ENABLE);
    #endif
    return true;
}

static bool driver_submit(const rg_audio_frame_t *frames, size_t count)
{
    float volume = state.muted ? 0.f : (state.volume * 0.01f);
    bool use_internal_dac = state.device == 0;
    rg_audio_frame_t buffer[DMA_BUFFER_LEN];
    size_t pos = 0;

    for (size_t i = 0; i < count; ++i)
    {
        int left = frames[i].left * volume;
        int right = frames[i].right * volume;

        if (use_internal_dac)
        {
        #if RG_AUDIO_USE_INT_DAC == 1
            left = ((left + right) >> 1) + 0x8000; // the internal DAC expects unsigned data
            right = 0;
        #elif RG_AUDIO_USE_INT_DAC == 2
            left = 0;
            right = ((left + right) >> 1) + 0x8000; // the internal DAC expects unsigned data
        #elif RG_AUDIO_USE_INT_DAC == 3
            // In two channel mode we use left and right as a differential mono output to increase resolution.
            int sample = (left + right) >> 1;
            if (sample > 0x7F00)
            {
                left = 0x8000 + (sample - 0x7F00);
                right = -0x8000 + 0x7F00;
            }
            else if (sample < -0x7F00)
            {
                left = 0x8000 + (sample + 0x7F00);
                right = -0x8000 + -0x7F00;
            }
            else
            {
                left = 0x8000;
                right = -0x8000 + sample;
            }
        #endif
        }

        // Clipping   (not necessary, we have (int16 * vol) and volume is never more than 1.0)
        // if (left > 32767) left = 32767; else if (left < -32768) left = -32767;
        // if (right > 32767) right = 32767; else if (right < -32768) right = -32767;

        // Queue
        buffer[pos].left = left;
        buffer[pos].right = right;

        if (i == count - 1 || ++pos == RG_COUNT(buffer))
        {
#ifdef RG_AUDIO_CODEC_ES8311
#ifdef RG_I2S_NEW_DRIVER
            if (codec_dev)
            {
                int wret = esp_codec_dev_write(codec_dev, (void *)buffer, pos * 4);
                if (wret != ESP_CODEC_DEV_OK)
                    RG_LOGW("ES8311 write error: %d", wret);
            }
            else
#endif
#endif
            {
            size_t written;
#ifdef RG_I2S_NEW_DRIVER
            if (i2s_channel_write(i2s_tx_handle, (void *)buffer, pos * 4, &written, 1000) != ESP_OK)
#else
            if (i2s_write(I2S_NUM_0, (void *)buffer, pos * 4, &written, 1000) != ESP_OK)
#endif
                RG_LOGW("I2S Submission error! Written: %d/%d\n", (int)written, (int)pos * 4);
            }
            pos = 0;
        }
    }
    return true;
}

static bool driver_set_mute(bool mute)
{
#ifdef RG_AUDIO_CODEC_ES8311
#ifdef RG_I2S_NEW_DRIVER
    if (codec_dev)
    {
        esp_codec_dev_set_out_mute(codec_dev, mute);
        RG_LOGI("ES8311 mute=%d pa_gpio=%d", mute, RG_GPIO_SND_AMP_ENABLE);
    }
    else
#endif
    {
        if (!rg_es8311_set_mute(mute))
            return false;
    }
#else
#ifndef RG_I2S_NEW_DRIVER
    i2s_zero_dma_buffer(I2S_NUM_0);
#endif
    #ifdef RG_GPIO_SND_AMP_ENABLE
    gpio_set_level(RG_GPIO_SND_AMP_ENABLE, mute ? MUTE_ENABLE : MUTE_DISABLE);
    #endif
#endif
    state.muted = mute;
    return true;
}

static bool driver_set_volume(int volume)
{
#ifdef RG_AUDIO_CODEC_ES8311
#ifdef RG_I2S_NEW_DRIVER
    // Keep software volume in submit path to avoid double-scaling; codec HW volume stays 100.
    if (codec_dev)
        esp_codec_dev_set_out_vol(codec_dev, 100);
    RG_LOGI("ES8311 volume req=%d (sw scaling, hw=100)", volume);
#else
    if (!rg_es8311_set_volume(volume))
        return false;
#endif
#else
#endif
    state.volume = volume;
    return true;
}

static const char *driver_get_error(void)
{
    return state.last_error;
}

const rg_audio_driver_t rg_audio_driver_i2s = {
    .name = "i2s",
    .init = driver_init,
    .deinit = driver_deinit,
    .submit = driver_submit,
    .set_mute = driver_set_mute,
    .set_volume = driver_set_volume,
    .set_sample_rate = driver_set_sample_rates,
    .get_error = driver_get_error,
};

#endif // RG_AUDIO_USE_INT_DAC || RG_AUDIO_USE_EXT_DAC
