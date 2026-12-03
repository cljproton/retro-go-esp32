#include "rg_system.h"
#include "rg_webdav.h"

#ifdef RG_ENABLE_VPAD_WS

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/stat.h>
#include <esp_http_client.h>
#include <esp_heap_caps.h>
#include <cJSON.h>
#include "rg_settings.h"

#define WEBDAV_BUF_SIZE 8192

static char webdav_base_url[512];
static char webdav_username[64];
static char webdav_password[64];
static bool webdav_initialized = false;

typedef struct { FILE *fp; char *buf; size_t len; size_t cap; } wd_sink_t;

static esp_err_t webdav_http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->user_data)
    {
        wd_sink_t *sink = (wd_sink_t *)evt->user_data;
        if (sink->fp)
            fwrite(evt->data, 1, evt->data_len, sink->fp);
        else
        {
            size_t need = sink->len + evt->data_len + 1;
            if (need > sink->cap)
            {
                size_t ncap = sink->cap ? sink->cap * 2 : 16384;
                while (ncap < need) ncap *= 2;
                char *nbuf = heap_caps_malloc(ncap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (!nbuf) nbuf = malloc(ncap);
                if (!nbuf) return ESP_FAIL;
                if (sink->buf) { memcpy(nbuf, sink->buf, sink->len); free(sink->buf); }
                sink->buf = nbuf; sink->cap = ncap;
            }
            memcpy(sink->buf + sink->len, evt->data, evt->data_len);
            sink->len += evt->data_len;
            sink->buf[sink->len] = '\0';
        }
    }
    return ESP_OK;
}

static int webdav_request(const char *method, const char *path, bool propfind, const void *body, size_t body_len, wd_sink_t *sink, int64_t range_start)
{
    char url[1024];
    if (strncmp(path, "http://", 7) == 0 || strncmp(path, "https://", 8) == 0)
        snprintf(url, sizeof(url), "%s", path);
    else if (path[0] == '/')
    {
        const char *host = strstr(webdav_base_url, "://");
        host = host ? strchr(host + 3, '/') : NULL;
        if (host)
            snprintf(url, sizeof(url), "%.*s%s", (int)(host - webdav_base_url), webdav_base_url, path);
        else
            snprintf(url, sizeof(url), "%s%s", webdav_base_url, path);
    }
    else
        snprintf(url, sizeof(url), "%s%s", webdav_base_url, path);

    esp_http_client_config_t config = {
        .url = url,
        .method = (strcmp(method, "GET") == 0) ? HTTP_METHOD_GET : (strcmp(method, "PROPFIND") == 0) ? HTTP_METHOD_PROPFIND : HTTP_METHOD_MKCOL,
        .event_handler = webdav_http_event_handler,
        .user_data = sink,
        .timeout_ms = 90000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client)
        return -1;

    if (webdav_username[0] || webdav_password[0])
    {
        esp_http_client_set_authtype(client, HTTP_AUTH_TYPE_BASIC);
        esp_http_client_set_username(client, webdav_username);
        esp_http_client_set_password(client, webdav_password);
    }

    if (propfind)
    {
        esp_http_client_set_header(client, "Depth", "1");
        esp_http_client_set_header(client, "Content-Type", "application/xml");
    }
    if (range_start >= 0)
    {
        char range[48];
        snprintf(range, sizeof(range), "bytes=%lld-", (long long)range_start);
        esp_http_client_set_header(client, "Range", range);
    }

    if (body && body_len > 0)
        esp_http_client_set_post_field(client, body, body_len);

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    return err == ESP_OK ? status : -1;
}

bool rg_webdav_init(const char *url, const char *username, const char *password)
{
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

bool rg_webdav_list(const char *path, rg_webdav_list_t *list, size_t offset, size_t limit, size_t *total)
{
    if (!webdav_initialized || !path || !list)
        return false;
    if (total) *total = 0;

    char propfind_xml[] = "<?xml version=\"1.0\" encoding=\"utf-8\" ?>"
                          "<D:propfind xmlns:D=\"DAV:\">"
                          "<D:prop>"
                          "<D:displayname/>"
                          "<D:resourcetype/>"
                          "<D:getcontentlength/>"
                          "</D:prop>"
                          "</D:propfind>";

    const char *tmp = "/sd/wd_tmp.xml";
    FILE *fp = fopen(tmp, "wb");
    if (!fp) { if (total) *total = 77777; return false; }
    wd_sink_t sink = {.fp = fp};
    int status = webdav_request("PROPFIND", path, true, propfind_xml, strlen(propfind_xml), &sink, -1);
    fclose(fp);

    if (status != 200 && status != 207)
    {
        if (total) *total = (size_t)(status < 0 ? 90000 + (size_t)(-status) : (size_t)status);
        remove(tmp);
        return false;
    }

    fp = fopen(tmp, "rb");
    if (!fp) { remove(tmp); return false; }
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    char *xml = heap_caps_malloc((size_t)sz + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!xml) xml = malloc((size_t)sz + 1);
    if (!xml) { fclose(fp); remove(tmp); if (total) *total = 88888; return false; }
    fread(xml, 1, (size_t)sz, fp);
    xml[sz] = '\0';
    fclose(fp);
    remove(tmp);

    list->entries = NULL;
    list->count = 0;
    list->capacity = 0;

    size_t seen = 0;
    const char *p = xml;
    while ((p = strstr(p, "<")) != NULL)
    {
        // find <*:response ...> or <response ...>
        const char *tag = p + 1;
        if (*tag == '/') { p++; continue; }
        const char *ns = strchr(tag, ':');
        const char *name = (ns && ns < tag + 8) ? ns + 1 : tag;
        if (strncmp(name, "response", 8) != 0 || (name[8] != '>' && name[8] != ' ' && name[8] != '\t' && name[8] != '\r' && name[8] != '\n'))
        { p++; continue; }

        const char *resp_end = strstr(p, "</");
        // find matching </*:response>
        const char *r_end = NULL;
        const char *q = p;
        while ((q = strstr(q, "</")) != NULL) {
            const char *tn = q + 2; const char *cn = strchr(tn, ':'); const char *rn = (cn && cn < tn + 8) ? cn + 1 : tn;
            if (strncmp(rn, "response", 8) == 0 && rn[8] == '>') { r_end = q; break; }
            q += 2;
        }
        if (!r_end) break;
        size_t rlen = (size_t)(r_end - p);
        char *resp = malloc(rlen + 1);
        if (!resp) break;
        memcpy(resp, p, rlen); resp[rlen] = '\0';

        // extract href
        char href[512] = {0}, dname[256] = {0};
        bool is_dir = false; long long fsize = 0;
        const char *h = strstr(resp, "href>");
        if (!h) h = strstr(resp, ":href>");
        if (h) { h = strchr(h, '>') + 1; const char *he = strstr(h, "</"); if (he) { size_t hl = (size_t)(he-h); if (hl >= sizeof(href)) hl = sizeof(href)-1; memcpy(href, h, hl); href[hl]=0; } }
        const char *dn = strstr(resp, "displayname>");
        if (!dn) dn = strstr(resp, ":displayname>");
        if (dn) { dn = strchr(dn, '>') + 1; const char *de = strstr(dn, "</"); if (de) { size_t dl = (size_t)(de-dn); if (dl >= sizeof(dname)) dl = sizeof(dname)-1; memcpy(dname, dn, dl); dname[dl]=0; } }
        const char *rt = strstr(resp, "resourcetype");
        if (rt) { const char *rte = strstr(rt, "</"); if (!rte) rte = rt + 200; if (strstr(rt, "collection") && strstr(rt, "collection") < rte) is_dir = true; }
        const char *cl = strstr(resp, "getcontentlength>");
        if (!cl) cl = strstr(resp, ":getcontentlength>");
        if (cl) { cl = strchr(cl, '>') + 1; fsize = atoll(cl); }

        free(resp);

        bool in_range = (limit == 0) || (seen >= offset && seen < offset + limit);
        seen++;
        if (href[0] && in_range) {
            if (list->count >= list->capacity) {
                size_t new_cap = list->capacity ? list->capacity * 2 : 16;
                rg_webdav_entry_t *ne = realloc(list->entries, new_cap * sizeof(rg_webdav_entry_t));
                if (!ne) { free(xml); rg_webdav_list_free(list); return false; }
                list->entries = ne; list->capacity = new_cap;
            }
            rg_webdav_entry_t *entry = &list->entries[list->count++];
            strncpy(entry->href, href, sizeof(entry->href)-1); entry->href[sizeof(entry->href)-1]=0;
            strncpy(entry->name, dname[0]?dname:href, sizeof(entry->name)-1); entry->name[sizeof(entry->name)-1]=0;
            entry->is_dir = is_dir;
            entry->size = (int64_t)fsize;
        }

        p = r_end + 2;
    }

    free(xml);
    if (total) *total = seen;
    return true;
}

rg_webdav_dl_result_t rg_webdav_download(const char *remote_path, const char *local_path, int64_t expected_size, bool force)
{
    if (!webdav_initialized || !remote_path || !local_path)
        return RG_WEBDAV_DL_FAILED;

    struct stat st;
    int64_t local_size = (stat(local_path, &st) == 0) ? (int64_t)st.st_size : -1;

    if (!force && expected_size > 0 && local_size == expected_size)
        return RG_WEBDAV_DL_SKIPPED;

    bool resume = !force && expected_size > 0 && local_size > 0 && local_size < expected_size;
    int64_t range_start = resume ? local_size : -1;
    const char *mode = resume ? "ab" : "wb";

    FILE *fp = fopen(local_path, mode);
    if (!fp)
        return RG_WEBDAV_DL_FAILED;

    wd_sink_t sink = {.fp = fp};
    int status = webdav_request("GET", remote_path, false, NULL, 0, &sink, range_start);

    // Server ignored Range and returned full content; restart from scratch
    if (resume && status == 200)
    {
        fclose(fp);
        fp = fopen(local_path, "wb");
        if (!fp)
            return RG_WEBDAV_DL_FAILED;
        wd_sink_t sink2 = {.fp = fp};
        status = webdav_request("GET", remote_path, false, NULL, 0, &sink2, -1);
        resume = false;
    }

    fclose(fp);

    bool ok = (status == 200 || status == 206);
    if (ok && expected_size > 0)
    {
        if (stat(local_path, &st) != 0 || (int64_t)st.st_size != expected_size)
            ok = false;
    }

    if (!ok)
    {
        struct stat fst;
        if (stat(local_path, &fst) != 0 || fst.st_size == 0)
            remove(local_path);
        return RG_WEBDAV_DL_FAILED;
    }

    return resume ? RG_WEBDAV_DL_RESUMED : RG_WEBDAV_DL_OK;
}


bool rg_webdav_search(const char *root, const char *keyword, rg_webdav_list_t *out, size_t max_results, size_t max_dirs)
{
    if (!webdav_initialized || !root || !keyword || !out) return false;
    if (max_results == 0) max_results = 200;
    if (max_dirs == 0) max_dirs = 64;

    out->entries = NULL; out->count = 0; out->capacity = 0;

    typedef struct { char *path; } wdir_t;
    wdir_t *stack = malloc(max_dirs * sizeof(wdir_t));
    if (!stack) return false;
    for (size_t i = 0; i < max_dirs; i++) stack[i].path = NULL;
    size_t top = 0;
    size_t dirs_scanned = 0;

    // push root
    if (top < max_dirs) { stack[top++].path = strdup(root); if (!stack[top-1].path) { free(stack); return false; } }

    char *kw = strdup(keyword);
    if (!kw) { free(stack); return false; }
    // tolower
    for (char *k = kw; *k; k++) { if (*k >= 'A' && *k <= 'Z') *k = *k + 32; }

    while (top > 0 && dirs_scanned < max_dirs && out->count < max_results)
    {
        top--;
        char *cur = stack[top].path; stack[top].path = NULL;
        if (!cur) continue;
        dirs_scanned++;

        rg_webdav_list_t lst;
        memset(&lst, 0, sizeof(lst));
        // list all entries in dir (limit=0 => get all)
        if (!rg_webdav_list(cur, &lst, 0, 0, NULL)) { free(cur); continue; }

        for (size_t i = 0; i < lst.count && out->count < max_results; i++)
        {
            rg_webdav_entry_t *e = &lst.entries[i];
            // skip self entry: PROPFIND returns the queried dir itself,
            // whose href may be a path while cur is a full URL
            const char *ht = e->href + strlen(e->href);
            while (ht > e->href && ht[-1] == '/') ht--;
            const char *ct = cur + strlen(cur);
            while (ct > cur && ct[-1] == '/') ct--;
            size_t hl = (size_t)(ht - e->href), cl = (size_t)(ct - cur);
            bool is_self = (hl <= cl && strncmp(ct - hl, e->href, hl) == 0) ||
                           (cl <= hl && strncmp(ht - cl, cur, cl) == 0);
            if (is_self) continue;

            if (e->is_dir)
            {
                // skip hidden dirs (.git etc.) - not game rom locations
                if (e->name[0] == '.') continue;
                if (top < max_dirs)
                {
                    stack[top].path = strdup(e->href);
                    if (stack[top].path) top++;
                }
                continue;
            }
            // file: check keyword match (case-insensitive)
            char *lname = strdup(e->name);
            if (lname)
            {
                for (char *p = lname; *p; p++) { if (*p >= 'A' && *p <= 'Z') *p = *p + 32; }
                if (strstr(lname, kw))
                {
                    // add to out
                    if (out->count >= out->capacity)
                    {
                        size_t nc = out->capacity ? out->capacity * 2 : 16;
                        rg_webdav_entry_t *ne = realloc(out->entries, nc * sizeof(rg_webdav_entry_t));
                        if (!ne) { free(lname); break; }
                        out->entries = ne; out->capacity = nc;
                    }
                    memcpy(&out->entries[out->count], e, sizeof(rg_webdav_entry_t));
                    // duplicate strings are not allocated separately here; we copied the struct. The href/name are in the struct (fixed arrays) - OK
                    out->count++;
                }
                free(lname);
            }
        }
        rg_webdav_list_free(&lst);
        free(cur);
    }

    free(kw);
    while (top > 0) { top--; if (stack[top].path) free(stack[top].path); }
    free(stack);
    return true;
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