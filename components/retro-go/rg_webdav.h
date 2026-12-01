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

bool rg_webdav_init(const char *url, const char *username, const char *password);
void rg_webdav_deinit(void);
bool rg_webdav_list(const char *path, rg_webdav_list_t *list);
bool rg_webdav_download(const char *remote_path, const char *local_path);
void rg_webdav_list_free(rg_webdav_list_t *list);