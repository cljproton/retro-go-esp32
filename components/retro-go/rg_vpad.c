#include "rg_system.h"
#include "rg_vpad.h"

#ifdef RG_ENABLE_VPAD

#include <string.h>

// 两路输入各自维护状态，任一超时后自动清零，避免丢包导致按键卡住
static uint32_t vpad_state[RG_VPAD_MAX_PLAYERS][RG_VPAD_SRC_COUNT];
static int64_t vpad_last_rx[RG_VPAD_MAX_PLAYERS][RG_VPAD_SRC_COUNT];
static uint32_t vpad_pulse[RG_VPAD_MAX_PLAYERS];
static int64_t vpad_pulse_until[RG_VPAD_MAX_PLAYERS];

// Key repeat tracking：对动作键做“松开一帧再按下”的连发
#define VPAD_REPEAT_MASK (RG_KEY_A | RG_KEY_B | RG_KEY_X | RG_KEY_Y | RG_KEY_L | RG_KEY_R)
static uint32_t vpad_repeat_keys[RG_VPAD_MAX_PLAYERS];
static uint32_t vpad_repeat_release[RG_VPAD_MAX_PLAYERS];
static int64_t vpad_repeat_at[RG_VPAD_MAX_PLAYERS];

void rg_vpad_init(void)
{
    memset(vpad_state, 0, sizeof(vpad_state));
    memset(vpad_last_rx, 0, sizeof(vpad_last_rx));
    memset(vpad_pulse, 0, sizeof(vpad_pulse));
    memset(vpad_pulse_until, 0, sizeof(vpad_pulse_until));
    memset(vpad_repeat_keys, 0, sizeof(vpad_repeat_keys));
    memset(vpad_repeat_release, 0, sizeof(vpad_repeat_release));
    memset(vpad_repeat_at, 0, sizeof(vpad_repeat_at));

    rg_vpad_udp_init();
#ifdef RG_ENABLE_VPAD_WS
    rg_vpad_ws_init();
#endif
    RG_LOGI("Virtual gamepad ready, UDP port %d", RG_VPAD_UDP_PORT);
}

void rg_vpad_set_state(rg_vpad_src_t src, uint32_t state)
{
    rg_vpad_set_state_player(0, src, state);
}

void rg_vpad_set_state_player(unsigned player, rg_vpad_src_t src, uint32_t state)
{
    if (player >= RG_VPAD_MAX_PLAYERS || (unsigned)src >= RG_VPAD_SRC_COUNT)
        return;
    int64_t now = rg_system_timer();
    uint32_t prev = vpad_state[player][src];
    uint32_t pressed = state & ~prev;

    if (pressed)
        rg_vpad_pulse_key_player(player, pressed);

    vpad_state[player][src] = state;
    vpad_last_rx[player][src] = now;
}

void rg_vpad_pulse_key(uint32_t key)
{
    rg_vpad_pulse_key_player(0, key);
}

void rg_vpad_pulse_key_player(unsigned player, uint32_t key)
{
    if (player >= RG_VPAD_MAX_PLAYERS)
        return;
    vpad_pulse[player] |= key;
    vpad_pulse_until[player] = rg_system_timer() + RG_VPAD_PULSE_US;
}

uint32_t rg_vpad_get_state(void)
{
    return rg_vpad_get_state_player(0);
}

uint32_t rg_vpad_get_state_player(unsigned player)
{
    if (player >= RG_VPAD_MAX_PLAYERS)
        return 0;
    int64_t now = rg_system_timer();
    uint32_t state = 0;

    for (int i = 0; i < RG_VPAD_SRC_COUNT; ++i)
    {
        if (now - vpad_last_rx[player][i] < RG_VPAD_TIMEOUT_US)
            state |= vpad_state[player][i];
        else
            vpad_state[player][i] = 0;
    }

    if (vpad_pulse[player])
    {
        if (now < vpad_pulse_until[player])
            state |= vpad_pulse[player];
        else
            vpad_pulse[player] = 0;
    }

    // Key repeat: 动作键长按后周期性松开一帧，制造重复按下沿
    uint32_t rep = state & VPAD_REPEAT_MASK;
    if (vpad_repeat_release[player]) {
        state &= ~vpad_repeat_release[player];
        vpad_repeat_release[player] = 0;
    } else if (rep) {
        if (vpad_repeat_keys[player] != rep) {
            vpad_repeat_keys[player] = rep;
            vpad_repeat_at[player] = now + RG_VPAD_REPEAT_DELAY_US;
        } else if (now >= vpad_repeat_at[player]) {
            vpad_repeat_release[player] = rep;
            state &= ~rep;
            vpad_repeat_at[player] = now + RG_VPAD_REPEAT_RATE_US;
        }
    } else {
        vpad_repeat_keys[player] = 0;
        vpad_repeat_at[player] = 0;
    }

    return state;
}

#endif
