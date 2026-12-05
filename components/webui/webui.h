#pragma once

#include <stdbool.h>

#define SETTING_WEBUI "HTTPFileServer"

void webui_start(void);
void webui_stop(void);
bool webui_reboot_pending(void);
