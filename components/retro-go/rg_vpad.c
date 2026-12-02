#include "rg_system.h"
#include "rg_vpad.h"

#ifdef RG_ENABLE_VPAD

#include <string.h>

// 两路输入各自维护状态，任一超时后自动清零，避免丢包导致按键卡住
static uint32_t vpad_state[RG_VPAD_SRC_COUNT];
static int64_t vpad_last_rx[RG_VPAD_SRC_COUNT];
static uint32_t vpad_pulse;
static int64_t vpad_pulse_until;

void rg_vpad_init(void)
{
    memset(vpad_state, 0, sizeof(vpad_state));
    memset(vpad_last_rx, 0, sizeof(vpad_last_rx));
    vpad_pulse = 0;
    vpad_pulse_until = 0;

    rg_vpad_udp_init();
#ifdef RG_ENABLE_VPAD_WS
    rg_vpad_ws_init();
#endif
    RG_LOGI("Virtual gamepad ready, UDP port %d", RG_VPAD_UDP_PORT);
}

void rg_vpad_set_state(rg_vpad_src_t src, uint32_t state)
{
    if ((unsigned)src < RG_VPAD_SRC_COUNT)
    {
        // 短按的 press/release 可能落在游戏两次轮询之间，锁存新按下的键 100ms
        uint32_t pressed = state & ~vpad_state[src];
        if (pressed)
            rg_vpad_pulse_key(pressed);
        vpad_state[src] = state;
        vpad_last_rx[src] = rg_system_timer();
    }
}

void rg_vpad_pulse_key(uint32_t key)
{
    vpad_pulse |= key;
    vpad_pulse_until = rg_system_timer() + RG_VPAD_PULSE_US;
}

uint32_t rg_vpad_get_state(void)
{
    int64_t now = rg_system_timer();
    uint32_t state = 0;

    for (int i = 0; i < RG_VPAD_SRC_COUNT; ++i)
    {
        if (now - vpad_last_rx[i] < RG_VPAD_TIMEOUT_US)
            state |= vpad_state[i];
        else
            vpad_state[i] = 0;
    }

    if (vpad_pulse)
    {
        if (now < vpad_pulse_until)
            state |= vpad_pulse;
        else
            vpad_pulse = 0;
    }

    return state;
}

#endif
