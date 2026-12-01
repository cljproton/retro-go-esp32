#include "rg_system.h"
#include "rg_vpad.h"

#if defined(RG_ENABLE_VPAD) && defined(RG_ENABLE_VPAD_WS)

#include <esp_http_server.h>
#include "vpad.html.h"

static httpd_handle_t vpad_httpd;
static uint32_t vpad_ws_state = 0;

static esp_err_t root_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_sendstr(req, vpad_html);
    return ESP_OK;
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    uint8_t payload[8] = {0};
    httpd_ws_frame_t frame = {0};
    frame.payload = payload;
    frame.len = 0;

    if (httpd_ws_recv_frame(req, &frame, sizeof(payload)) != ESP_OK)
        return ESP_OK;

    if (frame.len >= 2)
    {
        vpad_ws_state = payload[0] | ((uint32_t)payload[1] << 8);
        rg_vpad_set_state(RG_VPAD_SRC_WS, vpad_ws_state);
    }

    return ESP_OK;
}

bool rg_vpad_ws_init(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    if (httpd_start(&vpad_httpd, &config) != ESP_OK)
        return false;

    static const httpd_uri_t root_uri = {
        .uri = "/", .method = HTTP_GET, .handler = root_handler, .user_ctx = NULL,
    };
    static const httpd_uri_t ws_uri = {
        .uri = "/ws", .method = HTTP_GET, .handler = ws_handler,
        .user_ctx = NULL, .is_websocket = true,
    };

    httpd_register_uri_handler(vpad_httpd, &root_uri);
    httpd_register_uri_handler(vpad_httpd, &ws_uri);
    return true;
}

#endif
