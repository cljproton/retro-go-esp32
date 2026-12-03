#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if RG_ENABLE_BLUEPAD32
void rg_input_bt_init(void);
void rg_input_bt_deinit(void);
uint32_t rg_input_bt_get_state(void);
bool rg_input_bt_is_connected(void);
#else
static inline void rg_input_bt_init(void) {}
static inline void rg_input_bt_deinit(void) {}
static inline uint32_t rg_input_bt_get_state(void) { return 0; }
static inline bool rg_input_bt_is_connected(void) { return false; }
#endif

#ifdef __cplusplus
}
#endif
