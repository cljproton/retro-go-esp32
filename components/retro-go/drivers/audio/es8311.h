#pragma once

#include <stdbool.h>

#define RG_ES8311_ADDR 0x30

bool rg_es8311_init(int sample_rate);
bool rg_es8311_set_sample_rate(int sample_rate);
bool rg_es8311_set_volume(int volume);
bool rg_es8311_set_mute(bool mute);
