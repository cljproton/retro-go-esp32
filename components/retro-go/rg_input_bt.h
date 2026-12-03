#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef RG_BT_GAMEPAD_MAX
#define RG_BT_GAMEPAD_MAX 2
#endif

typedef struct {
    bool enabled;
    bool scanning;
    int connected;
    char devices[RG_BT_GAMEPAD_MAX][32];
} rg_bt_status_t;

#if RG_ENABLE_BLUEPAD32
void rg_input_bt_init(void);
void rg_input_bt_deinit(void);
uint32_t rg_input_bt_get_state(int index);
bool rg_input_bt_is_connected(int index);
void rg_input_bt_get_status(rg_bt_status_t *out);
void rg_input_bt_start_scan(void);
void rg_input_bt_stop_scan(void);
void rg_input_bt_forget_devices(void);
#else
static inline void rg_input_bt_init(void) {}
static inline void rg_input_bt_deinit(void) {}
static inline uint32_t rg_input_bt_get_state(int index) { (void)index; return 0; }
static inline bool rg_input_bt_is_connected(int index) { (void)index; return false; }
static inline void rg_input_bt_get_status(rg_bt_status_t *out) { if (out) { out->enabled=false; out->scanning=false; out->connected=0; for(int i=0;i<RG_BT_GAMEPAD_MAX;i++) out->devices[i][0]=0; } }
static inline void rg_input_bt_start_scan(void) {}
static inline void rg_input_bt_stop_scan(void) {}
static inline void rg_input_bt_forget_devices(void) {}
#endif

#ifdef __cplusplus
}
#endif
