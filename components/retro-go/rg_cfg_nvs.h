#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "rg_network.h"

#ifdef __cplusplus
extern "C" {
#endif

bool rg_cfg_nvs_get_wifi(int slot, rg_wifi_config_t *out);
bool rg_cfg_nvs_set_wifi(int slot, const rg_wifi_config_t *cfg);
bool rg_cfg_nvs_del_wifi(int slot);

bool rg_cfg_nvs_get_setup_done(void);
void rg_cfg_nvs_set_setup_done(bool done);

bool rg_cfg_nvs_get_wifi_enable(void);
void rg_cfg_nvs_set_wifi_enable(bool enable);
int  rg_cfg_nvs_get_wifi_slot(void);
void rg_cfg_nvs_set_wifi_slot(int slot);

bool rg_cfg_nvs_get_webdav(char *url, size_t url_sz, char *user, size_t user_sz, char *pass, size_t pass_sz);
void rg_cfg_nvs_set_webdav(const char *url, const char *user, const char *pass);

#ifdef __cplusplus
}
#endif
