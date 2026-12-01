#include "rg_system.h"
#include "gui.h"

#ifdef RG_ENABLE_NETWORKING
#include <esp_http_server.h>
#include <esp_wifi.h>
#include <dirent.h>
#include <stdio.h>
#include <cJSON.h>
#include <ctype.h>

// static const char webui_html[];
#include "webui.html.h"

#ifdef RG_ENABLE_VPAD_WS
#include "rg_webdav.h"
#endif

static httpd_handle_t server;
static char *http_buffer;

static char *urldecode(const char *str)
{
    char *new_string = strdup(str);
    char *ptr = new_string;
    while (ptr[0] && ptr[1] && ptr[2])
    {
        if (ptr[0] == '%' && isxdigit((unsigned char)ptr[1]) && isxdigit((unsigned char)ptr[2]))
        {
            char hex[] = {ptr[1], ptr[2], 0};
            *ptr = strtol(hex, NULL, 16);
            memmove(ptr + 1, ptr + 3, strlen(ptr + 3) + 1);
        }
        ptr++;
    }
    return new_string;
}

static int add_file(const rg_scandir_t *entry, void *arg)
{
    cJSON *obj = cJSON_CreateObject();
    cJSON_AddStringToObject(obj, "name", entry->basename);
    cJSON_AddNumberToObject(obj, "size", entry->size);
    cJSON_AddNumberToObject(obj, "mtime", entry->mtime);
    // cJSON_AddBoolToObject(obj, "is_file", entry->is_file);
    cJSON_AddBoolToObject(obj, "is_dir", entry->is_dir);
    cJSON_AddItemToArray((cJSON *)arg, obj);
    return RG_SCANDIR_CONTINUE;
}

static esp_err_t wifi_scan_request(wifi_ap_record_t *out, int *out_count)
{
    wifi_scan_config_t scan_config = {0};
    scan_config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    scan_config.scan_time.active.max = 300;
    esp_err_t err = esp_wifi_scan_start(&scan_config, true);
    if (err != ESP_OK)
        return err;

    uint16_t num = 32;
    wifi_ap_record_t *aps = malloc(num * sizeof(wifi_ap_record_t));
    if (aps)
    {
        esp_wifi_scan_get_ap_records(&num, aps);
        *out_count = num;
        memcpy(out, aps, num * sizeof(wifi_ap_record_t));
        free(aps);
    }
    else
        *out_count = 0;

    esp_wifi_clear_ap_list();
    return ESP_OK;
}

static esp_err_t http_api_handler(httpd_req_t *req)
{
    char http_buffer[1024] = {0};
    bool success = false;
    FILE *fp;

    if (httpd_req_recv(req, http_buffer, sizeof(http_buffer)) < 2)
        return ESP_FAIL;

    cJSON *content = cJSON_Parse(http_buffer);
    if (!content)
        return ESP_FAIL;

    const char *cmd = cJSON_GetStringValue(cJSON_GetObjectItem(content, "cmd")) ?: "-";
    const char *arg1 = cJSON_GetStringValue(cJSON_GetObjectItem(content, "arg1")) ?: "";
    const char *arg2 = cJSON_GetStringValue(cJSON_GetObjectItem(content, "arg2")) ?: "";

    cJSON *response = cJSON_CreateObject();

    gui.http_lock = true;

    if (strcmp(cmd, "list") == 0)
    {
        cJSON *array = cJSON_AddArrayToObject(response, "files");
        success = array && rg_storage_scandir(arg1, add_file, array, RG_SCANDIR_SORT | RG_SCANDIR_STAT);
    }
    else if (strcmp(cmd, "rename") == 0)
    {
        success = rename(arg1, arg2) == 0;
        gui_invalidate();
    }
    else if (strcmp(cmd, "delete") == 0)
    {
        success = rg_storage_delete(arg1);
        gui_invalidate();
    }
    else if (strcmp(cmd, "mkdir") == 0)
    {
        success = rg_storage_mkdir(arg1);
        gui_invalidate();
    }
    else if (strcmp(cmd, "touch") == 0)
    {
        success = (fp = fopen(arg1, "wb")) && fclose(fp) == 0;
        gui_invalidate();
    }
    else if (strcmp(cmd, "wifi_status") == 0)
    {
        rg_wifi_config_t config;
        cJSON_AddBoolToObject(response, "setup_mode", !rg_network_wifi_read_config(0, &config));
        cJSON_AddNumberToObject(response, "state", rg_network_get_info().state);
        cJSON_AddStringToObject(response, "ssid", config.ssid);
        success = true;
    }
    else if (strcmp(cmd, "wifi_scan") == 0)
    {
        wifi_ap_record_t aps[16];
        int count = 0;
        success = wifi_scan_request(aps, &count) == ESP_OK;
        cJSON *arr = cJSON_CreateArray();
        cJSON_AddItemToObject(response, "access_points", arr);
        if (success)
        {
            for (int i = 0; i < count; i++)
            {
                cJSON *ap = cJSON_CreateObject();
                cJSON_AddStringToObject(ap, "ssid", (const char *)aps[i].ssid);
                cJSON_AddNumberToObject(ap, "rssi", aps[i].rssi);
                cJSON_AddItemToArray(arr, ap);
            }
        }
    }
    else if (strcmp(cmd, "wifi_config") == 0)
    {
        // arg1 = SSID, arg2 = password
        rg_wifi_config_t config;
        memset(&config, 0, sizeof(config));
        strncpy(config.ssid, arg1, sizeof(config.ssid));
        strncpy(config.password, arg2, sizeof(config.password));
        config.ap_mode = false;

        rg_settings_set_string(NS_WIFI, "ssid", config.ssid);
        rg_settings_set_string(NS_WIFI, "password", config.password);
        rg_settings_set_number(NS_WIFI, "channel", config.channel);
        rg_settings_set_number(NS_WIFI, "mode", config.ap_mode);
        rg_settings_set_boolean(NS_WIFI, "Enable", true);
        rg_settings_set_number(NS_APP, "WiFiSetupDone", 1);
        rg_settings_commit();

        rg_network_wifi_set_config(&config);
        success = rg_network_wifi_start();
    }

    gui.http_lock = false;
#ifdef RG_ENABLE_VPAD_WS
    else if (strcmp(cmd, "webdav_config") == 0)
    {
        // arg1 = URL, arg2 = "username:password"
        char *url = strdup(arg1);
        char *userpass = arg2[0] ? strdup(arg2) : NULL;
        char *username = userpass;
        char *password = userpass ? strchr(userpass, ':') : NULL;
        if (password)
        {
            *password++ = '\0';
        }
        success = rg_webdav_init(url, username, password);
        free(url);
        if (userpass)
            free(userpass);
    }
    else if (strcmp(cmd, "webdav_list") == 0)
    {
        // arg1 = remote path
        rg_webdav_list_t list;
        if (rg_webdav_list(arg1, &list))
        {
            cJSON *array = cJSON_AddArrayToObject(response, "entries");
            for (size_t i = 0; i < list.count; ++i)
            {
                cJSON *obj = cJSON_CreateObject();
                cJSON_AddStringToObject(obj, "name", list.entries[i].name);
                cJSON_AddStringToObject(obj, "href", list.entries[i].href);
                cJSON_AddBoolToObject(obj, "is_dir", list.entries[i].is_dir);
                cJSON_AddNumberToObject(obj, "size", list.entries[i].size);
                cJSON_AddItemToArray(array, obj);
            }
            rg_webdav_list_free(&list);
            success = true;
        }
    }
    else if (strcmp(cmd, "webdav_download") == 0)
    {
        // arg1 = remote path, arg2 = local path
        success = rg_webdav_download(arg1, arg2);
    }
    else if (strcmp(cmd, "webdav_delete") == 0)
    {
        // arg1 = local path
        success = rg_storage_delete(arg1);
        gui_invalidate();
    }
    else if (strcmp(cmd, "webdav_clear_downloads") == 0)
    {
        // arg1 = confirm string "confirm"
        if (strcmp(arg1, "confirm") == 0)
        {
            // Delete all files under /sd/roms recursively
            // For simplicity, just remove the roms directory and recreate it
            success = rg_storage_delete("/sd/roms") && rg_storage_mkdir("/sd/roms");
            gui_invalidate();
        }
    }
#endif

    cJSON_AddBoolToObject(response, "success", success);

    char *response_text = cJSON_Print(response);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, response_text);
    free(response_text);

    cJSON_Delete(response);
    cJSON_Delete(content);

    return ESP_OK;
}

static esp_err_t http_upload_handler(httpd_req_t *req)
{
    char *filename = urldecode(req->uri);
    bool success = false;
    RG_LOGI("Receiving file: %s", filename);

    gui.http_lock = true;
    rg_task_delay(100);

    FILE *fp = fopen(filename, "wb");
    if (!fp)
        goto _done;

    size_t received = 0;

    while (received < req->content_len)
    {
        int length = httpd_req_recv(req, http_buffer, 0x8000);
        if (length <= 0)
            break;
        if (!fwrite(http_buffer, length, 1, fp))
        {
            RG_LOGE("Write failure at %d bytes", received);
            break;
        }
        received += length;
        rg_task_yield();
    }

    fclose(fp);

    RG_LOGI("Received %d/%d bytes", received, req->content_len);
    success = received == req->content_len;

    gui.http_lock = false;
    gui_invalidate();

_done:
    if (!success)
    {
        RG_LOGE("File receive error!");
        httpd_resp_sendstr(req, "ERROR");
        remove(filename);
        free(filename);
        return ESP_FAIL;
    }
    httpd_resp_sendstr(req, "OK");
    free(filename);
    return ESP_OK;
}

static esp_err_t http_download_handler(httpd_req_t *req)
{
    char *filename = urldecode(req->uri);
    FILE *fp;

    RG_LOGI("Serving file: %s", filename);

    gui.http_lock = true;

    if ((fp = fopen(filename, "rb")))
    {
        if (rg_extension_match(filename, "json log txt"))
            httpd_resp_set_type(req, "text/plain");
        else if (rg_extension_match(filename, "png") == 0)
            httpd_resp_set_type(req, "image/png");
        else if (rg_extension_match(filename, "jpg") == 0)
            httpd_resp_set_type(req, "image/jpg");
        else
            httpd_resp_set_type(req, "application/binary");

        for (size_t len; (len = fread(http_buffer, 1, 0x8000, fp));)
        {
            httpd_resp_send_chunk(req, http_buffer, len);
            rg_task_yield();
        }

        httpd_resp_send_chunk(req, NULL, 0);
        fclose(fp);
    }
    else
    {
        httpd_resp_send_404(req);
    }
    free(filename);

    gui.http_lock = false;

    return ESP_OK;
}

static esp_err_t http_get_handler(httpd_req_t *req)
{
    httpd_resp_sendstr(req, webui_html);
    return ESP_OK;
}

void webui_stop(void)
{
    if (!server) // Already stopped
        return;

    httpd_stop(server);
    server = NULL;

    free(http_buffer);
    http_buffer = NULL;
}

void webui_start(void)
{
    if (server) // Already started
        return;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.uri_match_fn = httpd_uri_match_wildcard;
    // IDF 默认 httpd 任务栈仅 4096，处理 WebUI 请求易溢出导致 LoadProhibited
    config.stack_size = 8 * 1024;

    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK)
    {
        RG_LOGE("Failed to start webserver: 0x%03X", err);
        return;
    }

    http_buffer = malloc(0x10000);

    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/",
        .method    = HTTP_GET,
        .handler   = http_get_handler,
    });

    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/api",
        .method    = HTTP_POST,
        .handler   = http_api_handler,
    });

    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/*",
        .method    = HTTP_GET,
        .handler   = http_download_handler,
    });

    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/*",
        .method    = HTTP_PUT,
        .handler   = http_upload_handler,
    });

    RG_ASSERT(http_buffer && server, "Something went wrong starting server");
    RG_LOGI("Web server started");
}

#endif
