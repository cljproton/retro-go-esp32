#pragma once

#include <stdbool.h>
#include <stdint.h>

// 虚拟手柄默认端口，手机端与固件需保持一致
#define RG_VPAD_UDP_PORT 12345
#define RG_VPAD_TIMEOUT_US 500000
#define RG_VPAD_PULSE_US 100000
#define RG_VPAD_MAX_PLAYERS 2

// Key repeat settings (can be overridden in target config.h)
#ifndef RG_VPAD_REPEAT_DELAY_US
#define RG_VPAD_REPEAT_DELAY_US 500000  // Initial delay before repeat starts (500ms)
#endif
#ifndef RG_VPAD_REPEAT_RATE_US
#define RG_VPAD_REPEAT_RATE_US 100000   // Repeat rate once started (100ms = 10Hz)
#endif

typedef enum
{
    RG_VPAD_SRC_UDP = 0,
    RG_VPAD_SRC_WS,
    RG_VPAD_SRC_COUNT,
} rg_vpad_src_t;

void rg_vpad_init(void);
bool rg_vpad_udp_init(void);
#ifdef RG_ENABLE_VPAD_WS
bool rg_vpad_ws_init(void);
#endif
void rg_vpad_set_state(rg_vpad_src_t src, uint32_t state);
void rg_vpad_set_state_player(unsigned player, rg_vpad_src_t src, uint32_t state);
void rg_vpad_pulse_key(uint32_t key);
void rg_vpad_pulse_key_player(unsigned player, uint32_t key);
uint32_t rg_vpad_get_state(void);
uint32_t rg_vpad_get_state_player(unsigned player);
#ifdef RG_ENABLE_VPAD_WS
#include <esp_http_server.h>
// 供 launcher webui 与非 launcher 的最小 vpad 服务共用：TCP_NODELAY、ping/echo、按键置位
esp_err_t rg_vpad_ws_handle_frame(httpd_req_t *req);
esp_err_t rg_vpad_ws_handle_frame_player(httpd_req_t *req, unsigned player);
#endif
