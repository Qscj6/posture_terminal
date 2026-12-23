#ifndef POSTURE_HTTP_API_H
#define POSTURE_HTTP_API_H

#include "net/http_server.h"

struct app;

/*
 * 业务 API 路由（作为 http_server_serve_one 的 route 回调，ctx = app_t*）：
 *   GET /                         内嵌中文监控页（web_page.h）
 *   GET /api/status               快照 JSON
 *   GET /api/control?cmd=...      控制命令，投递 EV_WEB_CMD 到事件队列（由 UI 线程执行）
 */
int http_api_route(void *ctx, const http_request_t *req, int client_fd);

#endif /* POSTURE_HTTP_API_H */
