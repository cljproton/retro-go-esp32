#include "rg_system.h"
#include "rg_vpad.h"

#ifdef RG_ENABLE_VPAD

#include <string.h>

// 两路输入各自维护状态，任一超时后自动清零，避免丢包导致按键卡住
static uint32_t vpad_state[RG_VPAD_MAX_PLAYERS][RG_VPAD_SRC_COUNT];
static int64_t vpad_last_rx[RG_VPAD_MAX_PLAYERS][RG_VPAD_SRC_COUNT];
static uint32_t vpad_pulse[RG_VPAD_MAX_PLAYERS];
static int64_t vpad_pulse_until[RG_VPAD_MAX_PLAYERS];

void rg_vpad_init(void)
{
    memset(vpad_state, 0, sizeof(vpad_state));
    memset(vpad_last_rx, 0, sizeof(vpad_last_rx));
    memset(vpad_pulse, 0, sizeof(vpad_pulse));
    memset(vpad_pulse_until, 0, sizeof(vpad_pulse_until));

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
    uint32_t pressed = state & ~vpad_state[player][src];
    if (pressed)
        rg_vpad_pulse_key_player(player, pressed);
    vpad_state[player][src] = state;
    vpad_last_rx[player][src] = rg_system_timer();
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

    return state;
}

#endif
