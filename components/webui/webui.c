#include "rg_system.h"

#ifdef RG_WEBUI_LAUNCHER
#include "gui.h"
#include "applications.h"
// 请求处理期间暂停 launcher 渲染
#define webui_http_lock(v) (gui.http_lock = (v))
#else
// 游戏 app 无 launcher GUI 和应用列表，提供最小占位
static volatile bool webui_http_lock_flag;
#define webui_http_lock(v) (webui_http_lock_flag = (v))
#define gui_invalidate() ((void)0)
typedef struct {
    const char *short_name, *description, *extensions;
    struct { const char *roms; } paths;
} retro_app_t;
static inline size_t application_list_platforms(const retro_app_t ***p) { if (p) *p = NULL; return 0; }
static inline const retro_app_t *application_find_platform(const char *n) { return NULL; }
#endif

#ifdef RG_ENABLE_NETWORKING
#include <esp_http_server.h>
#include <esp_wifi.h>
#include <dirent.h>
#include <sys/stat.h>
#include <stdio.h>
#include <cJSON.h>
#include <ctype.h>
#include "rg_cfg_nvs.h"

#define SETTING_WIFI_ENABLE   "Enable"
#define SETTING_WIFI_SLOT     "Slot"
#define SETTING_WIFI_SSID     "ssid"
#define SETTING_WIFI_PASSWORD "password"
#define SETTING_WIFI_CHANNEL  "channel"
#define SETTING_WIFI_MODE     "mode"
#define SETTING_WIFI_USE_STATIC "use_static"
#define SETTING_WIFI_STATIC_IP   "static_ip"
#define SETTING_WIFI_GATEWAY     "gateway"
#define SETTING_WIFI_NETMASK     "netmask"
#define SETTING_WIFI_DNS1        "dns1"
#define SETTING_WIFI_DNS2        "dns2"

// static const char webui_html[];
#include "webui.html.h"

#ifdef RG_ENABLE_VPAD_WS
#include "rg_webdav.h"
#include "rg_vpad.h"
#include "vpad.html.h"
#include "vpad2.html.h"

static esp_err_t vpad_root_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_send(req, (const char *)vpad_html_gz, vpad_html_gz_len);
    return ESP_OK;
}

static esp_err_t vpad2_root_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_send(req, (const char *)vpad2_html_gz, vpad2_html_gz_len);
    return ESP_OK;
}

static esp_err_t vpad_ws_handler(httpd_req_t *req)
{
    return rg_vpad_ws_handle_frame_player(req, 0);
}

static esp_err_t vpad2_ws_handler(httpd_req_t *req)
{
    return rg_vpad_ws_handle_frame_player(req, 1);
}
#endif

static httpd_handle_t server;
static volatile bool reboot_requested = false;

bool webui_reboot_pending(void)
{
    return reboot_requested;
}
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
    const char *arg3 = cJSON_GetStringValue(cJSON_GetObjectItem(content, "arg3")) ?: "";
    const char *arg4 = cJSON_GetStringValue(cJSON_GetObjectItem(content, "arg4")) ?: "";
    const char *arg5 = cJSON_GetStringValue(cJSON_GetObjectItem(content, "arg5")) ?: "";
    const char *arg6 = cJSON_GetStringValue(cJSON_GetObjectItem(content, "arg6")) ?: "";

    cJSON *response = cJSON_CreateObject();

    webui_http_lock(true);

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
    else if (strcmp(cmd, "format_sd") == 0)
    {
        success = rg_storage_format();
        gui_invalidate();
    }
    else if (strcmp(cmd, "wifi_status") == 0)
    {
        rg_network_t info = rg_network_get_info();
        rg_wifi_config_t config = {0};
        rg_network_wifi_read_config(0, &config);
        cJSON_AddBoolToObject(response, "setup_mode", !rg_cfg_nvs_get_setup_done());
        cJSON_AddNumberToObject(response, "state", info.state);
        cJSON_AddStringToObject(response, "ip", info.ip_addr);
        cJSON_AddStringToObject(response, "ssid", config.ssid[0] ? config.ssid : info.name);
        cJSON_AddNumberToObject(response, "rssi", info.rssi);
        cJSON_AddBoolToObject(response, "use_static", config.use_static_ip);
        cJSON_AddStringToObject(response, "static_ip", config.static_ip);
        cJSON_AddStringToObject(response, "gateway", config.gateway);
        cJSON_AddStringToObject(response, "netmask", config.netmask);
        cJSON_AddStringToObject(response, "dns1", config.dns1);
        cJSON_AddStringToObject(response, "dns2", config.dns2);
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
        rg_wifi_config_t cfg = {0};
        strlcpy(cfg.ssid, arg1, sizeof(cfg.ssid));
        strlcpy(cfg.password, arg2, sizeof(cfg.password));
        cfg.channel = 0;
        cfg.ap_mode = false;
        success = rg_network_wifi_write_config(0, &cfg);
        if (success)
        {
            rg_cfg_nvs_set_wifi_enable(true);
            rg_cfg_nvs_set_setup_done(true);
            reboot_requested = true;
        }
    }
    else if (strcmp(cmd, "static_ip_config") == 0)
    {
        // arg1 = enable, arg2 = ip, arg3 = gateway, arg4 = netmask, arg5 = dns1, arg6 = dns2
        rg_wifi_config_t cfg = {0};
        if (rg_network_wifi_read_config(0, &cfg))
        {
            cfg.use_static_ip = (strcmp(arg1, "1") == 0);
            if (cfg.use_static_ip)
            {
                strlcpy(cfg.static_ip, arg2, sizeof(cfg.static_ip));
                strlcpy(cfg.gateway, arg3, sizeof(cfg.gateway));
                strlcpy(cfg.netmask, arg4[0] ? arg4 : "255.255.255.0", sizeof(cfg.netmask));
                strlcpy(cfg.dns1, arg5, sizeof(cfg.dns1));
                strlcpy(cfg.dns2, arg6, sizeof(cfg.dns2));
            }
            success = rg_network_wifi_write_config(0, &cfg);
        }
    }
    else if (strcmp(cmd, "volume_get") == 0)
    {
        cJSON_AddNumberToObject(response, "volume", rg_audio_get_volume());
        success = true;
    }
    else if (strcmp(cmd, "volume_set") == 0)
    {
        // arg1 = volume percentage (0-100)
        int vol = atoi(arg1);
        if (vol >= 0 && vol <= 100)
        {
            rg_audio_set_volume(vol);
            rg_settings_commit();
            success = true;
        }
    }
#ifdef RG_ENABLE_VPAD_WS
    else if (strcmp(cmd, "webdav_config") == 0)
    {
        // arg1 = URL, arg2 = "username:password"
        char *url = strdup(arg1);
        char *userpass = arg2[0] ? strdup(arg2) : NULL;
        char *username = userpass;
        char *password = userpass ? strchr(userpass, ':') : NULL;
        if (password)
            *password++ = '\0';
        success = rg_webdav_init(url, username, password);
        if (success)
            rg_cfg_nvs_set_webdav(url, username ?: "", password ?: "");
        free(url);
        if (userpass)
            free(userpass);
    }
    else if (strcmp(cmd, "webdav_get_config") == 0)
    {
        char url[256] = {0}, user[64] = {0}, pass[64] = {0};
        bool configured = rg_cfg_nvs_get_webdav(url, sizeof(url), user, sizeof(user), pass, sizeof(pass));
        cJSON_AddStringToObject(response, "url", url);
        cJSON_AddStringToObject(response, "user", user);
        cJSON_AddStringToObject(response, "pass", pass);
        cJSON_AddBoolToObject(response, "configured", configured);
        success = true;
    }
    else if (strcmp(cmd, "webdav_list") == 0)
    {
        // arg1 = remote path, arg2 = offset, arg3 = limit
        size_t offset = arg2[0] ? (size_t)atoi(arg2) : 0;
        size_t limit = arg3[0] ? (size_t)atoi(arg3) : 50;
        size_t total = 0;
        rg_webdav_list_t list;
        if (rg_webdav_list(arg1, &list, offset, limit, &total))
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
            cJSON_AddNumberToObject(response, "offset", (double)offset);
            cJSON_AddNumberToObject(response, "limit", (double)limit);
            cJSON_AddNumberToObject(response, "total", (double)total);
            rg_webdav_list_free(&list);
            success = true;
        }
        else
        {
            struct stat st;
            cJSON_AddBoolToObject(response, "tmp_exists", stat("/sd/wd_tmp.xml", &st) == 0);
            cJSON_AddNumberToObject(response, "tmp_size", stat("/sd/wd_tmp.xml", &st) == 0 ? (double)st.st_size : -1);
            cJSON_AddNumberToObject(response, "total", (double)total);
        }
    }
    else if (strcmp(cmd, "webdav_search") == 0)
    {
        size_t max_results = arg3[0] ? (size_t)atoi(arg3) : 200;
        rg_webdav_list_t list;
        if (rg_webdav_search(arg1, arg2, &list, max_results, 64))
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
            cJSON_AddNumberToObject(response, "total", (double)list.count);
            rg_webdav_list_free(&list);
            success = true;
        }
    }
    else if (strcmp(cmd, "webdav_platforms") == 0)
    {
        const retro_app_t **plats = NULL;
        size_t n = application_list_platforms(&plats);
        cJSON *arr = cJSON_CreateArray();
        cJSON_AddItemToObject(response, "platforms", arr);
        for (size_t i = 0; i < n; i++)
        {
            cJSON *p = cJSON_CreateObject();
            cJSON_AddStringToObject(p, "name", plats[i]->short_name);
            cJSON_AddStringToObject(p, "desc", plats[i]->description);
            cJSON_AddStringToObject(p, "exts", plats[i]->extensions);
            cJSON_AddItemToArray(arr, p);
        }
        success = true;
    }
    else if (strcmp(cmd, "webdav_download") == 0)
    {
        // arg1=remote href, arg2=platform short_name (or legacy local path), arg3=expected_size, arg4=force
        const char *basename = strrchr(arg1, '/');
        basename = basename ? basename + 1 : arg1;
        bool force = (strcmp(arg4, "1") == 0 || strcmp(arg4, "true") == 0);
        int64_t expected = arg3[0] ? strtoll(arg3, NULL, 10) : -1;

        char local_path[RG_PATH_MAX * 2];
        bool legacy = (arg2[0] == '/' || strchr(arg2, '/'));
        if (legacy)
        {
            strlcpy(local_path, arg2, sizeof(local_path));
            char *dir = strdup(local_path);
            char *slash = strrchr(dir, '/');
            if (slash) { *slash = 0; rg_storage_mkdir(dir); }
            free(dir);
        }
        else
        {
            const retro_app_t *plat = application_find_platform(arg2);
            if (!plat)
            {
                cJSON_AddStringToObject(response, "error", "Unknown platform");
                goto webdav_dl_done;
            }
            rg_storage_mkdir(plat->paths.roms);
            char *decoded_name = urldecode(basename);
            snprintf(local_path, sizeof(local_path), "%s/%s", plat->paths.roms, decoded_name ? decoded_name : basename);
            free(decoded_name);
        }

        cJSON_AddStringToObject(response, "path", local_path);
        rg_webdav_dl_result_t res = rg_webdav_download(arg1, local_path, expected, force);
        const char *status_str = res == RG_WEBDAV_DL_SKIPPED ? "skipped" : res == RG_WEBDAV_DL_RESUMED ? "resumed" : res == RG_WEBDAV_DL_OK ? "ok" : "failed";
        cJSON_AddStringToObject(response, "status", status_str);
        success = (res != RG_WEBDAV_DL_FAILED);
        if (success)
            gui_invalidate();
webdav_dl_done:;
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

    webui_http_lock(false);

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

    // ROM 上传只写 /sd/roms/<平台>/<文件名>，避免任意路径写入
    const char *rom_root = "/sd/roms/";
    bool valid_root = filename && strncmp(filename, rom_root, strlen(rom_root)) == 0;
    const char *rel = valid_root ? filename + strlen(rom_root) : NULL;
    const char *slash = rel ? strrchr(rel, '/') : NULL;
    if (!valid_root ||
        !slash || slash == rel || strchr(slash + 1, '/') || strstr(rel, ".."))
    {
        RG_LOGW("Rejected upload path: %s", filename ? filename : "(null)");
        if (filename)
            free(filename);
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"路径无效，只允许上传到 /sd/roms/平台/文件名\",\"code\":\"BAD_PATH\"}");
        return ESP_OK;
    }
    const char *dirpath = rg_dirname(filename);
    bool dir_ok = rg_storage_mkdir(dirpath);
    if (!dir_ok)
    {
        RG_LOGE("mkdir failed for dir: %s", dirpath);
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_set_type(req, "application/json");
        char resp[160];
        snprintf(resp, sizeof(resp), "{\"ok\":false,\"error\":\"无法创建目录: %s\",\"code\":\"MKDIR_FAILED\"}", dirpath ? dirpath : "(null)");
        httpd_resp_sendstr(req, resp);
        webui_http_lock(false);
        free(filename);
        return ESP_OK;
    }
    RG_LOGI("Receiving file: %s (dir_ok=%d)", filename, (int)dir_ok);

    webui_http_lock(true);
    rg_task_delay(100);

    FILE *fp = fopen(filename, "wb");
    size_t received = 0;
    const char *err_code = NULL;
    char err_msg[192] = {0};
    int err_errno = 0;

    if (!fp)
    {
        err_errno = errno;
        err_code = "OPEN_FAILED";
        snprintf(err_msg, sizeof(err_msg), "无法打开文件进行写入（errno=%d），请检查存储是否可用", err_errno);
        RG_LOGE("fopen failed: %s errno=%d", filename, err_errno);
    }
    else
    {
        int timeouts = 0;
        while (received < req->content_len)
        {
            int length = httpd_req_recv(req, http_buffer, 0x8000);
            if (length == HTTPD_SOCK_ERR_TIMEOUT)
            {
                if (++timeouts > 12)
                {
                    err_code = "TIMEOUT";
                    snprintf(err_msg, sizeof(err_msg), "上传超时，已接收 %u/%u 字节", (unsigned)received, (unsigned)req->content_len);
                    RG_LOGE("Upload recv timeout after %u/%u bytes", (unsigned)received, (unsigned)req->content_len);
                    break;
                }
                continue;
            }
            if (length <= 0)
            {
                err_code = "RECV_ERROR";
                snprintf(err_msg, sizeof(err_msg), "连接中断，已接收 %u/%u 字节", (unsigned)received, (unsigned)req->content_len);
                RG_LOGE("Upload recv error %d after %u/%u bytes", length, (unsigned)received, (unsigned)req->content_len);
                break;
            }
            timeouts = 0;
            if (!fwrite(http_buffer, length, 1, fp))
            {
                err_errno = errno;
                err_code = "WRITE_FAILED";
                snprintf(err_msg, sizeof(err_msg), "写入失败，可能存储空间不足（errno=%d, 已接收 %u/%u 字节）", err_errno, (unsigned)received, (unsigned)req->content_len);
                RG_LOGE("Write failure at %u bytes: errno=%d ferror=%d", (unsigned)received, errno, ferror(fp));
                break;
            }
            received += length;
            rg_task_yield();
        }
        fclose(fp);
    }

    success = !err_code && received == req->content_len;
    if (!success && !err_code)
    {
        err_code = "INCOMPLETE";
        snprintf(err_msg, sizeof(err_msg), "上传未完成，已接收 %u/%u 字节", (unsigned)received, (unsigned)req->content_len);
        RG_LOGE("Upload incomplete: %u/%u bytes", (unsigned)received, (unsigned)req->content_len);
    }

    webui_http_lock(false);
    gui_invalidate();

    httpd_resp_set_type(req, "application/json");
    if (!success)
    {
        RG_LOGE("File receive error: %s (%s)", err_msg, err_code ? err_code : "UNKNOWN");
        remove(filename);
        char resp[320];
        snprintf(resp, sizeof(resp),
                 "{\"ok\":false,\"error\":\"%s\",\"code\":\"%s\",\"received\":%u,\"total\":%u}",
                 err_msg, err_code ? err_code : "UNKNOWN", (unsigned)received, (unsigned)req->content_len);
        httpd_resp_set_status(req, (err_code && strcmp(err_code, "TIMEOUT") == 0) ? "408 Request Timeout" : "500 Internal Server Error");
        httpd_resp_sendstr(req, resp);
        free(filename);
        return ESP_OK;
    }

    char resp[96];
    snprintf(resp, sizeof(resp), "{\"ok\":true,\"received\":%u,\"total\":%u}", (unsigned)received, (unsigned)req->content_len);
    httpd_resp_sendstr(req, resp);
    free(filename);
    return ESP_OK;
}

static esp_err_t http_download_handler(httpd_req_t *req)
{
    char *filename = urldecode(req->uri);
    FILE *fp;

    RG_LOGI("Serving file: %s", filename);

    webui_http_lock(true);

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

    webui_http_lock(false);

    return ESP_OK;
}

static esp_err_t http_get_handler(httpd_req_t *req)
{
    // If WiFi not configured, show setup page
    if (!rg_cfg_nvs_get_setup_done())
    {
        httpd_resp_set_type(req, "text/html");
        httpd_resp_sendstr(req,
            "<!DOCTYPE html><html><head><meta charset='utf-8'>"
            "<meta name='viewport' content='width=device-width,initial-scale=1'>"
            "<title>Retro-Go WiFi Setup</title>"
            "<style>"
            "body{font-family:sans-serif;max-width:420px;margin:24px auto;padding:16px;background:#111;color:#eee}"
            "h2{margin:0 0 8px}p{color:#aaa;margin:0 0 16px}"
            "input,button{width:100%;padding:12px;margin:6px 0;box-sizing:border-box;font-size:16px;border-radius:6px;border:1px solid #333}"
            "input{background:#1a1a1a;color:#eee}"
            "button{background:#2563eb;color:#fff;border:none;cursor:pointer}"
            "button:hover{background:#1d4ed8}"
            ".ghost{background:#222;border:1px solid #444}"
            ".ghost:hover{background:#333}"
            ".msg{margin:12px 0;min-height:20px;color:#f87171}"
            ".msg.ok{color:#4ade80}"
            ".ap{padding:10px;margin:4px 0;background:#1a1a1a;border:1px solid #333;border-radius:6px;cursor:pointer;text-align:left}"
            ".ap:hover{border-color:#2563eb}"
            ".ap small{color:#888}"
            "</style></head><body>"
            "<h2>Retro-Go WiFi Setup</h2>"
            "<p>选择或输入 WiFi 网络进行配网。</p>"
            "<button type='button' class='ghost' id='scan'>扫描 WiFi</button>"
            "<div id='aps'></div>"
            "<form id='f'>"
            "<input id='ssid' name='ssid' placeholder='WiFi 名称 (SSID)' required>"
            "<input id='pass' name='password' type='password' placeholder='密码（开放网络留空）'>"
            "<button type='submit' id='conn'>连接</button>"
            "</form>"
            "<div id='msg' class='msg'></div>"
            "<script>"
            "function api(cmd,a1,a2,a3){return fetch('/api',{method:'POST',headers:{'Content-Type':'application/json'},"
            "body:JSON.stringify({cmd:cmd,arg1:a1||'',arg2:a2||'',arg3:a3||''})}).then(r=>r.json())}"
            "function msg(t,ok){var e=document.getElementById('msg');e.textContent=t;e.className='msg'+(ok?' ok':'')}"
            "function scan(){msg('扫描中...');api('wifi_scan').then(r=>{"
            "var aps=r.access_points||[];var h='';"
            "aps.sort((a,b)=>(b.rssi||0)-(a.rssi||0));"
            "for(var i=0;i<aps.length;i++){var a=aps[i],s=a.ssid||'';"
            "if(!s)continue;h+='<div class=\"ap\" data-ssid=\"'+s.replace(/\"/g,'&quot;')+'\">'+s+' <small>'+a.rssi+'dBm</small></div>'}"
            "document.getElementById('aps').innerHTML=h||'<div class=\"msg\">未发现网络</div>';msg(aps.length?'选择网络或手动输入':'未发现网络，请重试')});"
            "}"
            "document.getElementById('scan').onclick=scan;"
            "document.getElementById('aps').onclick=function(e){var t=e.target.closest('.ap');if(!t)return;"
            "document.getElementById('ssid').value=t.getAttribute('data-ssid');document.getElementById('pass').focus()};"
            "document.getElementById('f').onsubmit=function(e){e.preventDefault();"
            "var ssid=document.getElementById('ssid').value,pass=document.getElementById('pass').value;"
            "msg('正在连接...');document.getElementById('conn').disabled=true;"
            "api('wifi_config',ssid,pass).then(r=>{"
            "if(r.success){msg('已保存，设备将重启连接...','ok');setTimeout(()=>location.reload(),4000)}"
            "else{msg(r.error||'连接失败');document.getElementById('conn').disabled=false}"
            "}).catch(()=>{msg('请求失败');document.getElementById('conn').disabled=false})};"
            "</script></body></html>");
        return ESP_OK;
    }
    
    // WiFi configured - serve file manager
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
    config.max_uri_handlers = 24;
    // IDF 默认 httpd 任务栈仅 4096，处理 WebUI 请求易溢出导致 LoadProhibited
    config.stack_size = 16 * 1024;
    // 提高优先级，避免 WebDAV/配网请求阻塞手柄帧处理
    config.task_priority = RG_TASK_PRIORITY_6;
    // 大文件上传在慢 WiFi 下可能长时间无数据，避免默认 5s 超时误判失败
    config.recv_wait_timeout = 15;
    config.send_wait_timeout = 15;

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

#ifdef RG_ENABLE_VPAD_WS
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/vpad",
        .method    = HTTP_GET,
        .handler   = vpad_root_handler,
    });
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/vpad2",
        .method    = HTTP_GET,
        .handler   = vpad2_root_handler,
    });

    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/vpad/ws",
        .method    = HTTP_GET,
        .handler   = vpad_ws_handler,
        .user_ctx  = NULL,
        .is_websocket = true,
    });
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/vpad2/ws",
        .method    = HTTP_GET,
        .handler   = vpad2_ws_handler,
        .user_ctx  = NULL,
        .is_websocket = true,
    });
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/ws",
        .method    = HTTP_GET,
        .handler   = vpad_ws_handler,
        .user_ctx  = NULL,
        .is_websocket = true,
    });
#endif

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
