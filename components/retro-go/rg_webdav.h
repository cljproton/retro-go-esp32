#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    char name[256];
    char href[512];
    bool is_dir;
    int64_t size;
} rg_webdav_entry_t;

typedef struct
{
    rg_webdav_entry_t *entries;
    size_t count;
    size_t capacity;
} rg_webdav_list_t;

typedef enum
{
    RG_WEBDAV_DL_FAILED = 0,
    RG_WEBDAV_DL_OK,
    RG_WEBDAV_DL_SKIPPED,
    RG_WEBDAV_DL_RESUMED,
} rg_webdav_dl_result_t;

bool rg_webdav_init(const char *url, const char *username, const char *password);
void rg_webdav_deinit(void);
bool rg_webdav_list(const char *path, rg_webdav_list_t *list, size_t offset, size_t limit, size_t *total);
bool rg_webdav_search(const char *root, const char *keyword, rg_webdav_list_t *out, size_t max_results, size_t max_dirs);
rg_webdav_dl_result_t rg_webdav_download(const char *remote_path, const char *local_path, int64_t expected_size, bool force);
void rg_webdav_list_free(rg_webdav_list_t *list);