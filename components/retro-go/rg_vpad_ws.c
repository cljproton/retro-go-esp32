#include "rg_system.h"
#include "rg_vpad.h"

#if defined(RG_ENABLE_VPAD) && defined(RG_ENABLE_VPAD_WS)

#include <esp_http_server.h>
#include <esp_timer.h>
#include <lwip/sockets.h>
#ifdef RG_ENABLE_NETWORKING
#include <esp_wifi.h>
#endif
#include <string.h>

static bool ws_nodelay = true;
static uint32_t ws_proc_us[RG_VPAD_MAX_PLAYERS];

esp_err_t rg_vpad_ws_handle_frame_player(httpd_req_t *req, unsigned player)
{
    if (player >= RG_VPAD_MAX_PLAYERS) player = 0;
    int64_t t0 = esp_timer_get_time();
    int fd = httpd_req_to_sockfd(req);
    int nodelay = ws_nodelay;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    // Two-step frame reception per ESP-IDF WebSocket API
    httpd_ws_frame_t frame = {.type = HTTPD_WS_TYPE_BINARY};
    esp_err_t ret = httpd_ws_recv_frame(req, &frame, 0);  // First call: get length
    if (ret != ESP_OK) {
        return ESP_OK;
    }
    if (frame.len == 0) {
        return ESP_OK;
    }
    uint8_t *payload = malloc(frame.len);
    if (!payload) {
        return ESP_OK;
    }
    frame.payload = payload;
    ret = httpd_ws_recv_frame(req, &frame, frame.len);  // Second call: get data
    if (ret != ESP_OK) {
        free(payload);
        return ESP_OK;
    }
    // A/B 开关：0xA5 0x5C + TCP_NODELAY + Wi-Fi 省电，便于同一固件量测对比
    if (frame.len >= 4 && payload[0] == 0xA5 && payload[1] == 0x5C)
    {
        ws_nodelay = payload[2] != 0;
        nodelay = ws_nodelay;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
#ifdef RG_ENABLE_NETWORKING
        esp_wifi_set_ps(payload[3] ? WIFI_PS_MAX_MODEM : WIFI_PS_NONE);
#endif
        free(payload);
        return ESP_OK;
    }

    // 状态回读：验证短按锁存是否生效
    if (frame.len >= 2 && payload[0] == 0xA5 && payload[1] == 0x5B)
    {
        uint32_t state = rg_vpad_get_state_player(player);
        uint8_t resp[4] = {0xA5, 0x5B, state & 0xff, state >> 8};
        httpd_ws_frame_t resp_frame = {.payload = resp, .len = 4, .type = HTTPD_WS_TYPE_BINARY};
        httpd_ws_send_frame(req, &resp_frame);
        free(payload);
        return ESP_OK;
    }

    // ping/echo：回传浏览器时间戳，附最近一帧「收帧→置位」耗时（微秒）
    if (frame.len >= 10 && payload[0] == 0xA5 && payload[1] == 0x5A)
    {
        uint8_t resp[14];
        resp[0] = 0xA5; resp[1] = 0x5A;
        memcpy(resp + 2, payload + 2, 8);  // echo timestamp
        memcpy(resp + 10, &ws_proc_us[player], sizeof(ws_proc_us[player]));
        httpd_ws_frame_t resp_frame = {.payload = resp, .len = 14, .type = HTTPD_WS_TYPE_BINARY};
        httpd_ws_send_frame(req, &resp_frame);
        free(payload);
        return ESP_OK;
    }

    if (frame.len >= 2)
    {
        uint32_t vpad_val = payload[0] | ((uint32_t)payload[1] << 8);
        rg_vpad_set_state_player(player, RG_VPAD_SRC_WS, vpad_val);
        ws_proc_us[player] = (uint32_t)(esp_timer_get_time() - t0);
    }
    free(payload);
    return ESP_OK;
}

esp_err_t rg_vpad_ws_handle_frame(httpd_req_t *req)
{
    return rg_vpad_ws_handle_frame_player(req, 0);
}

// 完整 WebUI 统一占用端口 80 并注册 /vpad、/vpad2、/ws 端点。
// 这里保持空实现，避免与 webui 重复起服务导致端口冲突。
bool rg_vpad_ws_init(void)
{
    return true;
}

#endif
