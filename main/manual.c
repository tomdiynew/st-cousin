/* See manual.h. Pack layout (little endian): "DBMN", u32 count, count x {char name[28]; u32 off; u32 len}, data.
 * A name ending in ".gz" is gzip data: GET /m/x.html finds "x.html.gz" and sends it with Content-Encoding: gzip. */
#include "manual.h"

#include <stdlib.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_partition.h"

#define MAGIC 0x4E4D4244  // "DBMN"

typedef struct {
    char     name[28];
    uint32_t off, len;
} entry_t;

static const esp_partition_t* part(void)
{
    static const esp_partition_t* p;
    if (!p) {
        p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "roms");
    }
    return p;
}

static bool find(const char* name, entry_t* out)
{
    const esp_partition_t* p = part();
    uint32_t               head[2];
    if (!p || esp_partition_read(p, 0, head, sizeof head) != ESP_OK || head[0] != MAGIC || head[1] > 200) {
        return false;
    }
    for (uint32_t i = 0; i < head[1]; i++) {
        if (esp_partition_read(p, 8 + i * sizeof(entry_t), out, sizeof *out) != ESP_OK) {
            return false;
        }
        out->name[sizeof out->name - 1] = 0;
        if (!strcmp(out->name, name)) {
            return out->off + out->len <= p->size;
        }
    }
    return false;
}

static const char* mime(const char* n)
{
    const char* e = strrchr(n, '.');
    if (!e) return "application/octet-stream";
    if (!strcmp(e, ".png")) return "image/png";
    if (!strcmp(e, ".webp")) return "image/webp";
    if (!strcmp(e, ".jpg")) return "image/jpeg";
    if (!strcmp(e, ".html")) return "text/html; charset=utf-8";
    if (!strcmp(e, ".json")) return "application/json";
    if (!strcmp(e, ".sh") || !strcmp(e, ".py")) return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

static esp_err_t m_get(httpd_req_t* req)
{
    const char* name = req->uri + strlen("/m/");
    char        n[sizeof(((entry_t*)0)->name)];
    if (strlen(name) >= sizeof n - 3 || strchr(name, '?')) {
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "no such file");
    }
    entry_t e;
    bool    gz = false;
    strcpy(n, name);
    if (!find(n, &e)) {
        strcat(n, ".gz");
        if (!find(n, &e)) {
            return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "manual not installed (tools/push.sh manual)");
        }
        gz = true;
    }
    httpd_resp_set_type(req, mime(name));
    httpd_resp_set_hdr(req, "Cache-Control", "max-age=600");
    if (gz) {
        httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    }
    char* buf = malloc(2048);
    if (!buf) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no memory");
    }
    esp_err_t err = ESP_OK;
    for (uint32_t o = 0; o < e.len && err == ESP_OK; o += 2048) {
        const uint32_t k = e.len - o < 2048 ? e.len - o : 2048;
        err              = esp_partition_read(part(), e.off + o, buf, k);
        if (err == ESP_OK) {
            err = httpd_resp_send_chunk(req, buf, k);
        }
    }
    free(buf);
    httpd_resp_send_chunk(req, NULL, 0);
    return err;
}

void manual_register_http(void* srv)
{
    const httpd_uri_t g = {.uri = "/m/*", .method = HTTP_GET, .handler = m_get};
    httpd_register_uri_handler((httpd_handle_t)srv, &g);
}
