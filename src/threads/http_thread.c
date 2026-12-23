#include "threads/http_thread.h"
#include "app.h"
#include "net/http_server.h"
#include "net/http_api.h"

#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>

/*
 * HTTP 服务线程（阶段 6）
 *   - 独占监听 socket（cfg.http_port，默认 8080；--no-http 时不创建本线程）
 *   - poll 200ms 检查停止标志；有新连接就 http_server_serve_one() 同步处理
 *   - 业务路由在 net/http_api.c：/（监控页）、/api/status、/api/control
 *   - 控制命令只投递 EV_WEB_CMD 到事件队列，由 UI 线程统一执行
 */

void *http_thread_main(void *arg)
{
    app_t *app = (app_t *)arg;
    int port = app->cfg.http_port;
    int listen_fd;

    pthread_setname_np(pthread_self(), "http");

    listen_fd = http_server_listen(port);
    if (listen_fd < 0) {
        LOGE("http: listen on port %d failed: %s", port, strerror(errno));
        app_thread_ready(app, TID_HTTP, 0, "listen failed");
        return NULL;
    }
    state_set_device(app, DEV_HTTP, 1);

    LOGI("http: listening on 0.0.0.0:%d", port);
    app_thread_ready(app, TID_HTTP, 1, "listening");

    while (!app_is_stopping(app)) {
        struct pollfd pfd;
        int rc;

        pfd.fd = listen_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;

        rc = poll(&pfd, 1, 200);
        if (rc < 0) {
            if (errno == EINTR) continue;
            LOGE("http: poll failed: %s", strerror(errno));
            break;
        }
        if (rc == 0) continue;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) break;

        if (http_server_serve_one(listen_fd, http_api_route, app) < 0) {
            LOGW("http: serve_one failed");
        }
    }

    close(listen_fd);
    state_set_device(app, DEV_HTTP, 0);
    LOGI("http thread exit");
    return NULL;
}
