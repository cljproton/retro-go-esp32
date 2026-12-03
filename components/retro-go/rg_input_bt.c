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
#include <bt/uni_bt.h>

typedef struct {
    atomic_uintptr_t device;
    atomic_uint_least32_t state;
    atomic_bool connected;
    char name[32];
} bt_slot_t;

static bt_slot_t slots[RG_BT_GAMEPAD_MAX];
static atomic_bool bt_scanning = false;
static atomic_bool bt_ready = false;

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
    if (gp->buttons & BUTTON_THUMB_L) state |= RG_KEY_OPTION;
    return state;
}

static int slot_for_device(uni_hid_device_t *d)
{
    uintptr_t p = (uintptr_t)d;
    for (int i = 0; i < RG_BT_GAMEPAD_MAX; ++i)
        if (atomic_load(&slots[i].device) == p)
            return i;
    return -1;
}

static int assign_slot(uni_hid_device_t *d)
{
    uintptr_t p = (uintptr_t)d;
    int slot = slot_for_device(d);
    if (slot >= 0) return slot;
    for (int i = 0; i < RG_BT_GAMEPAD_MAX; ++i)
    {
        uintptr_t expected = 0;
        if (atomic_compare_exchange_strong(&slots[i].device, &expected, p))
            return i;
    }
    return -1;
}

static void clear_slot(int slot)
{
    if (slot < 0 || slot >= RG_BT_GAMEPAD_MAX) return;
    atomic_store(&slots[slot].state, 0);
    atomic_store(&slots[slot].connected, false);
    atomic_store(&slots[slot].device, 0);
    slots[slot].name[0] = 0;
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
    atomic_store(&bt_ready, true);
    atomic_store(&bt_scanning, true);
    uni_bt_enable_new_connections_unsafe(true);
    uni_bt_start_scanning_and_autoconnect_unsafe();
}

static uni_error_t platform_on_device_discovered(bd_addr_t addr, const char *name, uint16_t cod, uint8_t rssi)
{
    ARG_UNUSED(addr); ARG_UNUSED(name); ARG_UNUSED(cod); ARG_UNUSED(rssi);
    return UNI_ERROR_SUCCESS;
}

static void platform_on_device_connected(uni_hid_device_t *d)
{
    int slot = assign_slot(d);
    RG_LOGI("Bluepad32 device connected: %p slot=%d", d, slot);
}

static void platform_on_device_disconnected(uni_hid_device_t *d)
{
    int slot = slot_for_device(d);
    RG_LOGI("Bluepad32 device disconnected: %p slot=%d", d, slot);
    clear_slot(slot);
    if (atomic_load(&bt_ready)) {
        atomic_store(&bt_scanning, true);
        uni_bt_start_scanning_and_autoconnect_safe();
    }
}

static uni_error_t platform_on_device_ready(uni_hid_device_t *d)
{
    int slot = assign_slot(d);
    if (slot < 0)
    {
        RG_LOGW("Bluepad32 no free slot for %p", d);
        return UNI_ERROR_NO_SLOTS;
    }
    atomic_store(&slots[slot].connected, true);
    const char *name = (d && d->name[0]) ? d->name : "Gamepad";
    snprintf(slots[slot].name, sizeof(slots[slot].name), "%.31s", name);
    RG_LOGI("Bluepad32 device ready: %p slot=%d name=%s", d, slot, slots[slot].name);
    if (d && d->report_parser.set_player_leds)
        d->report_parser.set_player_leds(d, (uint8_t)(1 << slot));
    int connected = 0;
    for (int i = 0; i < RG_BT_GAMEPAD_MAX; ++i)
        if (atomic_load(&slots[i].connected)) connected++;
    if (connected >= RG_BT_GAMEPAD_MAX) {
        uni_bt_stop_scanning_safe();
        atomic_store(&bt_scanning, false);
    }
    return UNI_ERROR_SUCCESS;
}

static void platform_on_controller_data(uni_hid_device_t *d, uni_controller_t *ctl)
{
    if (!ctl || ctl->klass != UNI_CONTROLLER_CLASS_GAMEPAD)
        return;
    int slot = slot_for_device(d);
    if (slot < 0) slot = assign_slot(d);
    if (slot < 0) return;
    atomic_store(&slots[slot].state, map_gamepad(&ctl->gamepad));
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
    for (int i = 0; i < RG_BT_GAMEPAD_MAX; ++i)
    {
        atomic_store(&slots[i].device, 0);
        atomic_store(&slots[i].state, 0);
        atomic_store(&slots[i].connected, false);
        slots[i].name[0] = 0;
    }
    RG_LOGI("Initializing Bluepad32 (max %d)...", RG_BT_GAMEPAD_MAX);
    rg_task_create("rg_btpad", &bt_task, NULL, 4 * 1024, RG_TASK_PRIORITY_4, 1);
}

void rg_input_bt_deinit(void)
{
}

uint32_t rg_input_bt_get_state(int index)
{
    if (index < 0 || index >= RG_BT_GAMEPAD_MAX) return 0;
    return (uint32_t)atomic_load(&slots[index].state);
}

bool rg_input_bt_is_connected(int index)
{
    if (index < 0 || index >= RG_BT_GAMEPAD_MAX) return false;
    return atomic_load(&slots[index].connected);
}

void rg_input_bt_get_status(rg_bt_status_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->enabled = atomic_load(&bt_ready);
    out->scanning = atomic_load(&bt_scanning);
    for (int i = 0; i < RG_BT_GAMEPAD_MAX; ++i)
    {
        if (atomic_load(&slots[i].connected))
        {
            out->connected++;
            snprintf(out->devices[i], sizeof(out->devices[i]), "%s", slots[i].name[0] ? slots[i].name : "Gamepad");
        }
    }
}

void rg_input_bt_start_scan(void)
{
    if (!atomic_load(&bt_ready)) return;
    atomic_store(&bt_scanning, true);
    uni_bt_start_scanning_and_autoconnect_safe();
}

void rg_input_bt_stop_scan(void)
{
    if (!atomic_load(&bt_ready)) return;
    atomic_store(&bt_scanning, false);
    uni_bt_stop_scanning_safe();
}

void rg_input_bt_forget_devices(void)
{
    if (!atomic_load(&bt_ready)) return;
    for (int i = 0; i < RG_BT_GAMEPAD_MAX; ++i)
        clear_slot(i);
    uni_bt_del_keys_safe();
}

#endif
