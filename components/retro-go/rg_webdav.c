#include "rg_system.h"
#include "rg_webdav.h"

#ifdef RG_ENABLE_VPAD_WS

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <esp_http_client.h>
#include <cJSON.h>
#include "rg_settings.h"

#define WEBDAV_BUF_SIZE 8192

static char webdav_base_url[512];
static char webdav_username[64];
static char webdav_password[64];
static bool webdav_initialized = false;

static esp_err_t webdav_http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->user_data)
    {
        FILE *fp = (FILE *)evt->user_data;
        fwrite(evt->data, 1, evt->data_len, fp);
    }
    return ESP_OK;
}

static bool webdav_request(const char *method, const char *path, const char *headers, const void *body, size_t body_len, FILE *out_file)
{
    char url[1024];
    snprintf(url, sizeof(url), "%s%s", webdav_base_url, path);

    esp_http_client_config_t config = {
        .url = url,
        .method = (strcmp(method, "GET") == 0) ? HTTP_METHOD_GET : (strcmp(method, "PROPFIND") == 0) ? HTTP_METHOD_PROPFIND : HTTP_METHOD_MKCOL,
        .event_handler = webdav_http_event_handler,
        .user_data = out_file,
        .timeout_ms = 30000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client)
        return false;

    if (webdav_username[0] || webdav_password[0])
    {
        char auth[128];
        int len = snprintf(auth, sizeof(auth), "%s:%s", webdav_username, webdav_password);
        esp_http_client_set_auth_data(client, auth, len);
    }

    if (headers)
    {
        esp_http_client_set_header(client, "Depth", "1");
        if (strcmp(method, "PROPFIND") == 0)
        {
            esp_http_client_set_header(client, "Content-Type", "application/xml");
        }
    }

    if (body && body_len > 0)
    {
        esp_http_client_set_post_field(client, body, body_len);
    }

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    return err == ESP_OK && (status == 200 || status == 201 || status == 207);
}

bool rg_webdav_init(const char *url, const char *username, const char *password)
{
    if (webdav_initialized)
        return true;

    if (!url || !url[0])
        return false;

    strncpy(webdav_base_url, url, sizeof(webdav_base_url) - 1);
    webdav_base_url[sizeof(webdav_base_url) - 1] = '\0';

    if (username)
    {
        strncpy(webdav_username, username, sizeof(webdav_username) - 1);
        webdav_username[sizeof(webdav_username) - 1] = '\0';
    }
    else
        webdav_username[0] = '\0';

    if (password)
    {
        strncpy(webdav_password, password, sizeof(webdav_password) - 1);
        webdav_password[sizeof(webdav_password) - 1] = '\0';
    }
    else
        webdav_password[0] = '\0';

    webdav_initialized = true;
    return true;
}

void rg_webdav_deinit(void)
{
    webdav_initialized = false;
    webdav_base_url[0] = '\0';
    webdav_username[0] = '\0';
    webdav_password[0] = '\0';
}

bool rg_webdav_list(const char *path, rg_webdav_list_t *list)
{
    if (!webdav_initialized || !path || !list)
        return false;

    char propfind_xml[] = "<?xml version=\"1.0\" encoding=\"utf-8\" ?>"
                          "<D:propfind xmlns:D=\"DAV:\">"
                          "<D:prop>"
                          "<D:displayname/>"
                          "<D:resourcetype/>"
                          "<D:getcontentlength/>"
                          "<D:getlastmodified/>"
                          "</D:prop>"
                          "</D:propfind>";

    char temp_file[L_tmpnam];
    tmpnam(temp_file);
    FILE *fp = fopen(temp_file, "w+");
    if (!fp)
        return false;

    bool ok = webdav_request("PROPFIND", path, "Content-Type: application/xml", propfind_xml, strlen(propfind_xml), fp);
    fclose(fp);

    if (!ok)
    {
        remove(temp_file);
        return false;
    }

    // Parse XML response
    fp = fopen(temp_file, "r");
    if (!fp)
    {
        remove(temp_file);
        return false;
    }

    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    char *xml = malloc(size + 1);
    fread(xml, 1, size, fp);
    xml[size] = '\0';
    fclose(fp);
    remove(temp_file);

    cJSON *root = cJSON_Parse(xml);
    free(xml);
    if (!root)
        return false;

    cJSON *multistatus = cJSON_GetObjectItem(root, "multistatus");
    if (!cJSON_IsArray(multistatus))
    {
        cJSON_Delete(root);
        return false;
    }

    list->entries = NULL;
    list->count = 0;
    list->capacity = 0;

    cJSON *response;
    cJSON_ArrayForEach(response, multistatus)
    {
        cJSON *href = cJSON_GetObjectItem(response, "href");
        cJSON *propstat = cJSON_GetObjectItem(response, "propstat");
        if (!href || !propstat)
            continue;

        cJSON *prop = cJSON_GetObjectItem(propstat, "prop");
        if (!prop)
            continue;

        cJSON *resourcetype = cJSON_GetObjectItem(prop, "resourcetype");
        cJSON *displayname = cJSON_GetObjectItem(prop, "displayname");
        cJSON *contentlength = cJSON_GetObjectItem(prop, "getcontentlength");

        if (list->count >= list->capacity)
        {
            size_t new_cap = list->capacity ? list->capacity * 2 : 16;
            rg_webdav_entry_t *new_entries = realloc(list->entries, new_cap * sizeof(rg_webdav_entry_t));
            if (!new_entries)
            {
                cJSON_Delete(root);
                rg_webdav_list_free(list);
                return false;
            }
            list->entries = new_entries;
            list->capacity = new_cap;
        }

        rg_webdav_entry_t *entry = &list->entries[list->count++];
        strncpy(entry->href, cJSON_GetStringValue(href), sizeof(entry->href) - 1);
        entry->href[sizeof(entry->href) - 1] = '\0';

        entry->is_dir = (resourcetype && cJSON_GetObjectItem(resourcetype, "collection"));
        if (displayname)
            strncpy(entry->name, cJSON_GetStringValue(displayname), sizeof(entry->name) - 1);
        else
            entry->name[0] = '\0';

        entry->size = contentlength ? cJSON_GetNumberValue(contentlength) : 0;
    }

    cJSON_Delete(root);
    return true;
}

bool rg_webdav_download(const char *remote_path, const char *local_path)
{
    if (!webdav_initialized || !remote_path || !local_path)
        return false;

    FILE *fp = fopen(local_path, "wb");
    if (!fp)
        return false;

    bool ok = webdav_request("GET", remote_path, NULL, NULL, 0, fp);
    fclose(fp);

    if (!ok)
        remove(local_path);

    return ok;
}

void rg_webdav_list_free(rg_webdav_list_t *list)
{
    if (list && list->entries)
    {
        free(list->entries);
        list->entries = NULL;
        list->count = 0;
        list->capacity = 0;
    }
}

#endif