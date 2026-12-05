// Target definition: 无名科技 星智 Cube 2.0 TFT WiFi
#define RG_TARGET_NAME             "XINGZHI-CUBE-2.0TFT-WIFI"

// TF卡(SDSPI)优先，未插卡回退到内部 flash vfs 分区。
// 引脚为同厂商 xingzhi-abs-2.0 候选值，需实板验证。
#define RG_STORAGE_ROOT             "/sd"
#define RG_STORAGE_SDSPI_HOST       SPI2_HOST
#define RG_STORAGE_SDSPI_SPEED      SDMMC_FREQ_DEFAULT
#define RG_GPIO_SDSPI_MISO          GPIO_NUM_39
#define RG_GPIO_SDSPI_MOSI          GPIO_NUM_40
#define RG_GPIO_SDSPI_CLK           GPIO_NUM_38
#define RG_GPIO_SDSPI_CS            GPIO_NUM_46
#define RG_STORAGE_FLASH_PARTITION  "vfs"

// Audio: ES8311 codec over I2C, I2S 由 esp_driver_i2s 驱动（参考 xiaozhi: 24kHz, I2S master 输出 MCLK）
#define RG_AUDIO_USE_INT_DAC        0
#define RG_AUDIO_USE_EXT_DAC        1
#define RG_AUDIO_CODEC_ES8311
#define RG_GPIO_I2C_SDA             GPIO_NUM_41
#define RG_GPIO_I2C_SCL             GPIO_NUM_42
#define RG_GPIO_SND_I2S_MCK         GPIO_NUM_5
#define RG_GPIO_SND_I2S_BCK         GPIO_NUM_6
#define RG_GPIO_SND_I2S_WS          GPIO_NUM_4
#define RG_GPIO_SND_I2S_DATA        GPIO_NUM_15
#define RG_GPIO_SND_I2S_DIN         GPIO_NUM_17
#define RG_GPIO_SND_AMP_ENABLE      GPIO_NUM_3

// Video: ST7789 292x240, SPI3, 竖屏
#define RG_SCREEN_DRIVER            0
#define RG_SCREEN_HOST              SPI3_HOST
#define RG_SCREEN_SPEED             SPI_MASTER_FREQ_40M
#define RG_SCREEN_BACKLIGHT         1
#define RG_SCREEN_WIDTH             292
#define RG_SCREEN_HEIGHT            240
#define RG_SCREEN_ROTATION          5   // MV|MY|BGR：SWAP_XY=true, MIRROR_Y=true (MV=0x20, MY=0x80, BGR=0x08 = 0xA8)
#define RG_SCREEN_RGB_BGR           1   // BGR 顺序
#define RG_SCREEN_VISIBLE_AREA      {0, 0, 0, 0}
#define RG_SCREEN_SAFE_AREA         {0, 0, 0, 0}
#define RG_SCREEN_INIT()                                                                    \
    ILI9341_CMD(0x21);                          /* Display inversion ON */                   \
    ILI9341_CMD(0xE0, 0xD0, 0x00, 0x05, 0x0E, 0x15, 0x0D, 0x37, 0x43, 0x47, 0x09, 0x15, 0x12, 0x16, 0x19); \
    ILI9341_CMD(0xE1, 0xD0, 0x00, 0x05, 0x0D, 0x0C, 0x06, 0x2D, 0x44, 0x40, 0x0E, 0x1C, 0x18, 0x16, 0x19); \
    ILI9341_CMD(0xBB, 0x2B);                    /* VCOM */                                  \
    ILI9341_CMD(0xC0, 0x2C);                    /* LCM control */                           \
    ILI9341_CMD(0xC2, 0x01, 0xFF);                                                          \
    ILI9341_CMD(0xC3, 0x11);                                                                \
    ILI9341_CMD(0xC4, 0x20);                                                                \
    ILI9341_CMD(0xC6, 0x0F);                    /* 60Hz */                                   \
    ILI9341_CMD(0xD0, 0xA4, 0xA1);              /* Power control 1 */                        \
    ILI9341_CMD(0x2A, 0x00, 0x00, 0x01, 0x23);  /* Column 0..291 */                         \
    ILI9341_CMD(0x2B, 0x00, 0x00, 0x00, 0xEF);  /* Row 0..239 */

// Input: 只有 BOOT、电源键和音量 ADC 键，其余用虚拟手柄
#define RG_GAMEPAD_ADC_MAP {\
    {RG_KEY_VOLUP,   ADC_UNIT_1, ADC_CHANNEL_1, ADC_ATTEN_DB_11, 1100, 2800},\
    {RG_KEY_VOLDOWN, ADC_UNIT_1, ADC_CHANNEL_1, ADC_ATTEN_DB_11, 50, 1000},\
}
#define RG_GAMEPAD_GPIO_MAP {\
    {RG_KEY_START,  .num = GPIO_NUM_0,  .pullup = 1, .level = 0},\
    {RG_KEY_SELECT, .num = GPIO_NUM_16, .pullup = 1, .level = 0},\
}

// Battery: ADC1/CH6，保留 xiaozhi 的量程换算
#define RG_BATTERY_DRIVER           1
#define RG_BATTERY_ADC_UNIT         ADC_UNIT_1
#define RG_BATTERY_ADC_CHANNEL      ADC_CHANNEL_6
#define RG_BATTERY_CALC_PERCENT(raw) (((raw) * 2.f - 3500.f) / (4200.f - 3500.f) * 100.f)
#define RG_BATTERY_CALC_VOLTAGE(raw) ((raw) * 2.f * 0.001f)

// 开机保持：GPIO48 是电源锁存，必须尽早拉高；GPIO5 为 ES8311 供电使能（参考 xiaozhi PWR_EN_GPIO）；GPIO16 为 Power_Dec；GPIO1 为 POWER_USB_IN
#define RG_CUSTOM_PLATFORM_INIT()                             \
    gpio_set_direction(GPIO_NUM_48, GPIO_MODE_OUTPUT);       \
    gpio_set_level(GPIO_NUM_48, 1);                          \
    gpio_set_direction(GPIO_NUM_21, GPIO_MODE_OUTPUT);       \
    gpio_set_level(GPIO_NUM_21, 1);                          \
    gpio_set_direction(GPIO_NUM_5, GPIO_MODE_OUTPUT);        \
    gpio_set_level(GPIO_NUM_5, 1);                           \
    gpio_set_direction(GPIO_NUM_16, GPIO_MODE_OUTPUT);       \
    gpio_set_level(GPIO_NUM_16, 1);                          \
    gpio_set_direction(GPIO_NUM_1, GPIO_MODE_OUTPUT);        \
    gpio_set_level(GPIO_NUM_1, 1);                           \
    gpio_set_direction(RG_GPIO_LCD_CS, GPIO_MODE_OUTPUT);    \
    gpio_set_level(RG_GPIO_LCD_CS, 1);                       \
    rg_task_delay(200);

// LCD pins
#define RG_GPIO_LCD_MISO            GPIO_NUM_NC
#define RG_GPIO_LCD_MOSI            GPIO_NUM_10
#define RG_GPIO_LCD_CLK             GPIO_NUM_9
#define RG_GPIO_LCD_CS              GPIO_NUM_14
#define RG_GPIO_LCD_DC              GPIO_NUM_8
#define RG_GPIO_LCD_BCKL            GPIO_NUM_13
#define RG_GPIO_LCD_RST             GPIO_NUM_18
