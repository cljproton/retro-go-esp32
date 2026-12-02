#include "rg_cfg_nvs.h"
#include "rg_system.h"

#ifdef RG_ENABLE_NETWORKING
#include <nvs.h>
#include <nvs_flash.h>
#include <string.h>
#include <stdio.h>
#include <cJSON.h>

#define NVS_NS "rg_cfg"

static nvs_handle_t open_nvs(nvs_open_mode_t mode)
{
    nvs_handle_t h = 0;
    if (nvs_open(NVS_NS, mode, &h) != ESP_OK)
        return 0;
    return h;
}

static void wifi_key(int slot, char *out, size_t out_sz)
{
    snprintf(out, out_sz, "wifi_%d", slot);
}

bool rg_cfg_nvs_get_wifi(int slot, rg_wifi_config_t *out)
{
    if (!out || slot < 0 || slot > 99) return false;
    memset(out, 0, sizeof(*out));
    char key[16]; wifi_key(slot, key, sizeof(key));
    nvs_handle_t h = open_nvs(NVS_READONLY);
    if (!h) return false;
    size_t len = 0;
    esp_err_t err = nvs_get_str(h, key, NULL, &len);
    if (err != ESP_OK || len == 0 || len > 2048) { nvs_close(h); return false; }
    char *buf = malloc(len);
    if (!buf) { nvs_close(h); return false; }
    err = nvs_get_str(h, key, buf, &len);
    nvs_close(h);
    if (err != ESP_OK) { free(buf); return false; }
    cJSON *j = cJSON_Parse(buf);
    free(buf);
    if (!j) return false;
    const char *s;
    if ((s = cJSON_GetStringValue(cJSON_GetObjectItem(j, "ssid"))))     strlcpy(out->ssid, s, sizeof(out->ssid));
    if ((s = cJSON_GetStringValue(cJSON_GetObjectItem(j, "password")))) strlcpy(out->password, s, sizeof(out->password));
    out->channel = cJSON_GetNumberValue(cJSON_GetObjectItem(j, "channel"));
    out->ap_mode = cJSON_IsTrue(cJSON_GetObjectItem(j, "ap_mode"));
    out->use_static_ip = cJSON_IsTrue(cJSON_GetObjectItem(j, "use_static_ip"));
    if ((s = cJSON_GetStringValue(cJSON_GetObjectItem(j, "static_ip")))) strlcpy(out->static_ip, s, sizeof(out->static_ip));
    if ((s = cJSON_GetStringValue(cJSON_GetObjectItem(j, "gateway"))))   strlcpy(out->gateway, s, sizeof(out->gateway));
    if ((s = cJSON_GetStringValue(cJSON_GetObjectItem(j, "netmask"))))   strlcpy(out->netmask, s, sizeof(out->netmask));
    if ((s = cJSON_GetStringValue(cJSON_GetObjectItem(j, "dns1"))))      strlcpy(out->dns1, s, sizeof(out->dns1));
    if ((s = cJSON_GetStringValue(cJSON_GetObjectItem(j, "dns2"))))      strlcpy(out->dns2, s, sizeof(out->dns2));
    cJSON_Delete(j);
    return out->ssid[0] != '\0';
}

bool rg_cfg_nvs_set_wifi(int slot, const rg_wifi_config_t *cfg)
{
    if (!cfg || slot < 0 || slot > 99) return false;
    cJSON *j = cJSON_CreateObject();
    if (!j) return false;
    cJSON_AddStringToObject(j, "ssid", cfg->ssid);
    cJSON_AddStringToObject(j, "password", cfg->password);
    cJSON_AddNumberToObject(j, "channel", cfg->channel);
    cJSON_AddBoolToObject(j, "ap_mode", cfg->ap_mode);
    cJSON_AddBoolToObject(j, "use_static_ip", cfg->use_static_ip);
    cJSON_AddStringToObject(j, "static_ip", cfg->static_ip);
    cJSON_AddStringToObject(j, "gateway", cfg->gateway);
    cJSON_AddStringToObject(j, "netmask", cfg->netmask);
    cJSON_AddStringToObject(j, "dns1", cfg->dns1);
    cJSON_AddStringToObject(j, "dns2", cfg->dns2);
    char *buf = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    if (!buf) return false;
    char key[16]; wifi_key(slot, key, sizeof(key));
    nvs_handle_t h = open_nvs(NVS_READWRITE);
    if (!h) { free(buf); return false; }
    esp_err_t err = nvs_set_str(h, key, buf);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    free(buf);
    return err == ESP_OK;
}

bool rg_cfg_nvs_del_wifi(int slot)
{
    if (slot < 0 || slot > 99) return false;
    char key[16]; wifi_key(slot, key, sizeof(key));
    nvs_handle_t h = open_nvs(NVS_READWRITE);
    if (!h) return false;
    nvs_erase_key(h, key);
    esp_err_t err = nvs_commit(h);
    nvs_close(h);
    return err == ESP_OK;
}

bool rg_cfg_nvs_get_setup_done(void)
{
    nvs_handle_t h = open_nvs(NVS_READONLY);
    if (!h) return false;
    uint8_t v = 0;
    esp_err_t err = nvs_get_u8(h, "setup_done", &v);
    nvs_close(h);
    return err == ESP_OK && v;
}

void rg_cfg_nvs_set_setup_done(bool done)
{
    nvs_handle_t h = open_nvs(NVS_READWRITE);
    if (!h) return;
    nvs_set_u8(h, "setup_done", done ? 1 : 0);
    nvs_commit(h);
    nvs_close(h);
}

bool rg_cfg_nvs_get_wifi_enable(void)
{
    nvs_handle_t h = open_nvs(NVS_READONLY);
    if (!h) return false;
    uint8_t v = 0;
    esp_err_t err = nvs_get_u8(h, "wifi_en", &v);
    nvs_close(h);
    return err == ESP_OK && v;
}

void rg_cfg_nvs_set_wifi_enable(bool enable)
{
    nvs_handle_t h = open_nvs(NVS_READWRITE);
    if (!h) return;
    nvs_set_u8(h, "wifi_en", enable ? 1 : 0);
    nvs_commit(h);
    nvs_close(h);
}

int rg_cfg_nvs_get_wifi_slot(void)
{
    nvs_handle_t h = open_nvs(NVS_READONLY);
    if (!h) return 0;
    int32_t v = 0;
    esp_err_t err = nvs_get_i32(h, "wifi_slot", &v);
    nvs_close(h);
    return err == ESP_OK ? (int)v : 0;
}

void rg_cfg_nvs_set_wifi_slot(int slot)
{
    nvs_handle_t h = open_nvs(NVS_READWRITE);
    if (!h) return;
    nvs_set_i32(h, "wifi_slot", slot);
    nvs_commit(h);
    nvs_close(h);
}

bool rg_cfg_nvs_get_webdav(char *url, size_t url_sz, char *user, size_t user_sz, char *pass, size_t pass_sz)
{
    if (url && url_sz) url[0] = '\0';
    if (user && user_sz) user[0] = '\0';
    if (pass && pass_sz) pass[0] = '\0';
    nvs_handle_t h = open_nvs(NVS_READONLY);
    if (!h) return false;
    size_t len;
    bool ok = false;
    if (url && url_sz) { len = url_sz; if (nvs_get_str(h, "wd_url", url, &len) == ESP_OK && url[0]) ok = true; }
    if (user && user_sz) { len = user_sz; nvs_get_str(h, "wd_user", user, &len); }
    if (pass && pass_sz) { len = pass_sz; nvs_get_str(h, "wd_pass", pass, &len); }
    nvs_close(h);
    return ok;
}

void rg_cfg_nvs_set_webdav(const char *url, const char *user, const char *pass)
{
    nvs_handle_t h = open_nvs(NVS_READWRITE);
    if (!h) return;
    if (url)  nvs_set_str(h, "wd_url", url);
    if (user) nvs_set_str(h, "wd_user", user);
    if (pass) nvs_set_str(h, "wd_pass", pass);
    nvs_commit(h);
    nvs_close(h);
}

#else
// Stubs when networking disabled
bool rg_cfg_nvs_get_wifi(int slot, rg_wifi_config_t *out) { (void)slot; (void)out; return false; }
bool rg_cfg_nvs_set_wifi(int slot, const rg_wifi_config_t *cfg) { (void)slot; (void)cfg; return false; }
bool rg_cfg_nvs_del_wifi(int slot) { (void)slot; return false; }
bool rg_cfg_nvs_get_setup_done(void) { return false; }
void rg_cfg_nvs_set_setup_done(bool done) { (void)done; }
bool rg_cfg_nvs_get_wifi_enable(void) { return false; }
void rg_cfg_nvs_set_wifi_enable(bool enable) { (void)enable; }
int  rg_cfg_nvs_get_wifi_slot(void) { return 0; }
void rg_cfg_nvs_set_wifi_slot(int slot) { (void)slot; }
bool rg_cfg_nvs_get_webdav(char *url, size_t url_sz, char *user, size_t user_sz, char *pass, size_t pass_sz) {
    if (url && url_sz) url[0] = 0; if (user && user_sz) user[0] = 0; if (pass && pass_sz) pass[0] = 0; return false; }
void rg_cfg_nvs_set_webdav(const char *url, const char *user, const char *pass) { (void)url; (void)user; (void)pass; }
#endif
