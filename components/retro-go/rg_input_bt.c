#include "rg_system.h"
#include "rg_input_bt.h"
#include "rg_input.h"

#if RG_ENABLE_BLUEPAD32

#include <string.h>
#include <stdatomic.h>

#include <btstack_port_esp32.h>
#include <btstack_run_loop.h>
#include <btstack_stdio_esp32.h>
#include <uni.h>

static atomic_uint_least32_t bt_gamepad_state = 0;
static atomic_bool bt_connected = false;

static inline uint32_t map_gamepad(const uni_gamepad_t *gp)
{
    uint32_t state = 0;
    if (!gp) return 0;
    if (gp->dpad & DPAD_UP)    state |= RG_KEY_UP;
    if (gp->dpad & DPAD_DOWN)  state |= RG_KEY_DOWN;
    if (gp->dpad & DPAD_LEFT)  state |= RG_KEY_LEFT;
    if (gp->dpad & DPAD_RIGHT) state |= RG_KEY_RIGHT;
    if (gp->buttons & BUTTON_A) state |= RG_KEY_A;
    if (gp->buttons & BUTTON_B) state |= RG_KEY_B;
    if (gp->buttons & BUTTON_X) state |= RG_KEY_X;
    if (gp->buttons & BUTTON_Y) state |= RG_KEY_Y;
    if (gp->buttons & BUTTON_SHOULDER_L) state |= RG_KEY_L;
    if (gp->buttons & BUTTON_SHOULDER_R) state |= RG_KEY_R;
    if (gp->misc_buttons & MISC_BUTTON_START)  state |= RG_KEY_START;
    if (gp->misc_buttons & MISC_BUTTON_SELECT) state |= RG_KEY_SELECT;
    if (gp->misc_buttons & MISC_BUTTON_HOME)   state |= RG_KEY_MENU;
    // Thumb/stick press as OPTION fallback
    if (gp->buttons & BUTTON_THUMB_L) state |= RG_KEY_OPTION;
    return state;
}

static void platform_init(int argc, const char **argv)
{
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);
    RG_LOGI("Bluepad32 platform init");
}

static void platform_on_init_complete(void)
{
    RG_LOGI("Bluepad32 init complete, starting scan/autoconnect");
    uni_bt_start_scanning_and_autoconnect_unsafe();
    uni_bt_allow_incoming_connections(true);
}

static uni_error_t platform_on_device_discovered(bd_addr_t addr, const char *name, uint16_t cod, uint8_t rssi)
{
    ARG_UNUSED(addr); ARG_UNUSED(name); ARG_UNUSED(cod); ARG_UNUSED(rssi);
    return UNI_ERROR_SUCCESS;
}

static void platform_on_device_connected(uni_hid_device_t *d)
{
    ARG_UNUSED(d);
    RG_LOGI("Bluepad32 device connected");
}

static void platform_on_device_disconnected(uni_hid_device_t *d)
{
    ARG_UNUSED(d);
    atomic_store(&bt_gamepad_state, 0);
    atomic_store(&bt_connected, false);
    RG_LOGI("Bluepad32 device disconnected");
}

static uni_error_t platform_on_device_ready(uni_hid_device_t *d)
{
    RG_LOGI("Bluepad32 device ready: %p", d);
    atomic_store(&bt_connected, true);
    if (d && d->report_parser.set_player_leds)
        d->report_parser.set_player_leds(d, 0x01);
    return UNI_ERROR_SUCCESS;
}

static void platform_on_controller_data(uni_hid_device_t *d, uni_controller_t *ctl)
{
    ARG_UNUSED(d);
    if (!ctl) return;
    if (ctl->klass == UNI_CONTROLLER_CLASS_GAMEPAD)
        atomic_store(&bt_gamepad_state, map_gamepad(&ctl->gamepad));
    else if (ctl->klass == UNI_CONTROLLER_CLASS_BALANCE_BOARD)
        return;
}

static const uni_property_t *platform_get_property(uni_property_idx_t idx)
{
    ARG_UNUSED(idx);
    return NULL;
}

static void platform_on_oob_event(uni_platform_oob_event_t event, void *data)
{
    ARG_UNUSED(data);
    RG_LOGI("Bluepad32 OOB event: %d", (int)event);
}

static struct uni_platform *get_platform(void)
{
    static struct uni_platform plat = {
        .name = "retro-go",
        .init = platform_init,
        .on_init_complete = platform_on_init_complete,
        .on_device_discovered = platform_on_device_discovered,
        .on_device_connected = platform_on_device_connected,
        .on_device_disconnected = platform_on_device_disconnected,
        .on_device_ready = platform_on_device_ready,
        .on_oob_event = platform_on_oob_event,
        .on_controller_data = platform_on_controller_data,
        .get_property = platform_get_property,
    };
    return &plat;
}

static void bt_task(void *arg)
{
    ARG_UNUSED(arg);
#ifdef CONFIG_ESP_CONSOLE_UART
#ifndef CONFIG_BLUEPAD32_USB_CONSOLE_ENABLE
    btstack_stdio_init();
#endif
#endif
    btstack_init();
    uni_platform_set_custom(get_platform());
    uni_init(0, NULL);
    btstack_run_loop_execute();
    for (;;) rg_task_delay(1000);
}

void rg_input_bt_init(void)
{
    static bool initialized = false;
    if (initialized) return;
    initialized = true;
    RG_LOGI("Initializing Bluepad32...");
    rg_task_create("rg_btpad", &bt_task, NULL, 4 * 1024, RG_TASK_PRIORITY_5, 1);
}

void rg_input_bt_deinit(void)
{
    // Bluepad32/BTstack does not support clean deinit; keep task alive.
}

uint32_t rg_input_bt_get_state(void)
{
    return atomic_load(&bt_gamepad_state);
}

bool rg_input_bt_is_connected(void)
{
    return atomic_load(&bt_connected);
}

#endif
