#ifndef POSTURE_HTTP_SERVER_H
#define POSTURE_HTTP_SERVER_H

#include <stddef.h>

#define HTTP_REQ_MAX 4096

/*
 * 极简 HTTP/1.1 服务器底座（只支持 GET，Connection: close）
 *   - http_server_listen(): 创建监听 socket（SO_REUSEADDR、非阻塞）
 *   - http_server_serve_one(): accept 一个连接 -> 读请求头 -> 调 route 回调 -> 关连接
 *   - route 返回 1 表示已发送响应；返回 0 时底座自动回 404
 *   - 响应辅助函数在 hdr 里带 Content-Type / Content-Length / Cache-Control / Connection
 */

typedef struct {
    char method[8];        /* GET */
    char target[512];      /* 原始请求目标（不含空格） */
    char path[256];        /* target 中 '?' 之前的路径 */
    char query[256];       /* '?' 之后的查询串（无则为空） */
} http_request_t;

typedef int (*http_route_fn)(void *ctx, const http_request_t *req, int client_fd);

int  http_server_listen(int port);      /* 返回 listen fd，失败 -1（errno 保留） */
int  http_server_serve_one(int listen_fd, http_route_fn route, void *ctx);

void http_send_response(int fd, int status, const char *content_type,
                        const void *body, size_t body_len);
void http_send_simple(int fd, int status, const char *content_type, const char *body);
void http_send_json(int fd, int status, const char *json);

/* 查询串工具：http_query_get(query, "cmd", out, sizeof(out)) 返回 1 表示找到 */
int  http_query_get(const char *query, const char *key, char *val, size_t vallen);
int  http_url_decode(const char *src, char *dst, size_t dstlen);

#endif /* POSTURE_HTTP_SERVER_H */
