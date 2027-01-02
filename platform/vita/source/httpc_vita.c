// The httpc calls of source/retro_ach.c on libcurl. The whole answer is read when the request
// begins; httpcDownloadData hands it over.
#include <3ds.h>

#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vita_support.h"

typedef struct {
  CURL *curl;
  struct curl_slist *headers;
  char *body;
  size_t size, cap, pos;
  CURLcode result;
  long status;
} Request;

enum { kMaxBody = 8 * 1024 * 1024 };

static size_t OnBody(char *data, size_t size, size_t n, void *user) {
  Request *r = (Request *)user;
  const size_t bytes = size * n;
  if (r->size + bytes > kMaxBody) return 0;
  if (r->size + bytes > r->cap) {
    size_t cap = r->cap ? r->cap * 2 : 64 * 1024;
    while (cap < r->size + bytes) cap *= 2;
    char *bigger = (char *)realloc(r->body, cap);
    if (!bigger) return 0;
    r->body = bigger, r->cap = cap;
  }
  memcpy(r->body + r->size, data, bytes);
  r->size += bytes;
  return bytes;
}

Result httpcInit(u32 shared_mem) {
  (void)shared_mem;
  if (!Vita_NetStart()) return -1;
  return curl_global_init(CURL_GLOBAL_ALL) == CURLE_OK ? 0 : -2;
}
void httpcExit(void) {}

Result httpcOpenContext(httpcContext *ctx, HTTPC_RequestMethod method, const char *url, u32 use_proxy) {
  (void)use_proxy;
  Request *r = (Request *)calloc(1, sizeof(*r));
  ctx->impl = r;
  if (!r) return -1;
  r->curl = curl_easy_init();
  if (!r->curl) {
    free(r);
    ctx->impl = NULL;
    return -2;
  }
  curl_easy_setopt(r->curl, CURLOPT_URL, url);
  if (method == HTTPC_METHOD_POST) curl_easy_setopt(r->curl, CURLOPT_POST, 1L);
  curl_easy_setopt(r->curl, CURLOPT_SSL_VERIFYPEER, 0L);   // no certificate store an app can read, as on the 3DS
  curl_easy_setopt(r->curl, CURLOPT_SSL_VERIFYHOST, 0L);
  curl_easy_setopt(r->curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(r->curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(r->curl, CURLOPT_CONNECTTIMEOUT, 15L);
  curl_easy_setopt(r->curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
  curl_easy_setopt(r->curl, CURLOPT_LOW_SPEED_TIME, 20L);
  curl_easy_setopt(r->curl, CURLOPT_WRITEFUNCTION, OnBody);
  curl_easy_setopt(r->curl, CURLOPT_WRITEDATA, r);
  return 0;
}

Result httpcCloseContext(httpcContext *ctx) {
  Request *r = (Request *)ctx->impl;
  if (!r) return 0;
  curl_easy_cleanup(r->curl);
  curl_slist_free_all(r->headers);
  free(r->body);
  free(r);
  ctx->impl = NULL;
  return 0;
}

Result httpcAddRequestHeaderField(httpcContext *ctx, const char *name, const char *value) {
  Request *r = (Request *)ctx->impl;
  char line[512];
  snprintf(line, sizeof(line), "%s: %s", name, value);
  r->headers = curl_slist_append(r->headers, line);
  return 0;
}

Result httpcAddPostDataRaw(httpcContext *ctx, const u32 *data, u32 size) {
  Request *r = (Request *)ctx->impl;
  curl_easy_setopt(r->curl, CURLOPT_POSTFIELDSIZE, (long)size);
  curl_easy_setopt(r->curl, CURLOPT_COPYPOSTFIELDS, (const char *)data);
  return 0;
}

Result httpcBeginRequest(httpcContext *ctx) {
  Request *r = (Request *)ctx->impl;
  curl_easy_setopt(r->curl, CURLOPT_HTTPHEADER, r->headers);
  r->result = curl_easy_perform(r->curl);
  curl_easy_getinfo(r->curl, CURLINFO_RESPONSE_CODE, &r->status);
  return r->result != CURLE_OK && !r->status ? -(Result)(1000 + r->result) : 0;
}

Result httpcGetResponseStatusCodeTimeout(httpcContext *ctx, u32 *status, u64 timeout_ns) {
  (void)timeout_ns;
  *status = (u32)((Request *)ctx->impl)->status;
  return 0;
}

Result httpcDownloadData(httpcContext *ctx, u8 *buf, u32 size, u32 *got) {
  Request *r = (Request *)ctx->impl;
  const size_t left = r->size - r->pos, n = left < size ? left : size;
  memcpy(buf, r->body + r->pos, n);
  r->pos += n;
  *got = (u32)n;
  if (r->pos < r->size) return (Result)HTTPC_RESULTCODE_DOWNLOADPENDING;
  return r->result == CURLE_OK ? 0 : -(Result)(1000 + r->result);
}
