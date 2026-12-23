#include "net/http_server.h"
#include "common/log.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

/*
 * 极简 HTTP 服务器底座实现
 *   - 一次只服务一个连接（浏览器 2 次/秒轮询完全够用）
 *   - 收请求头带 1 秒总超时、最多 HTTP_REQ_MAX 字节，避免慢客户端卡住线程
 *   - 响应发送处理短写/信号中断，带 MSG_NOSIGNAL
 */

static int64_t http_now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;
}

static const char *status_text(int code)
{
    switch (code) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 503: return "Service Unavailable";
    default:  return "Error";
    }
}

static int send_all(int fd, const void *buf, size_t len)
{
    const char *p = (const char *)buf;

    while (len > 0) {
        ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

int http_server_listen(int port)
{
    int fd;
    int yes = 1;
    struct sockaddr_in addr;

    fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;

    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        int e = errno;
        close(fd);
        errno = e;
        return -1;
    }
    if (listen(fd, 4) < 0) {
        int e = errno;
        close(fd);
        errno = e;
        return -1;
    }
    return fd;
}

void http_send_response(int fd, int status, const char *content_type,
                        const void *body, size_t body_len)
{
    char hdr[512];
    int n;

    n = snprintf(hdr, sizeof(hdr),
                 "HTTP/1.1 %d %s\r\n"
                 "Content-Type: %s\r\n"
                 "Content-Length: %lu\r\n"
                 "Cache-Control: no-store\r\n"
                 "Connection: close\r\n"
                 "\r\n",
                 status, status_text(status), content_type,
                 (unsigned long)body_len);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(hdr)) n = (int)sizeof(hdr) - 1;

    if (send_all(fd, hdr, (size_t)n) != 0) return;
    if (body && body_len > 0) {
        send_all(fd, body, body_len);
    }
}

void http_send_simple(int fd, int status, const char *content_type, const char *body)
{
    http_send_response(fd, status, content_type, body,
                       body ? strlen(body) : 0);
}

void http_send_json(int fd, int status, const char *json)
{
    http_send_response(fd, status, "application/json; charset=utf-8",
                       json, strlen(json));
}

/* ---------------- 查询串工具 ---------------- */

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int http_url_decode(const char *src, char *dst, size_t dstlen)
{
    size_t i = 0, o = 0;

    if (!dst || dstlen == 0) return -1;

    while (src && src[i] && o + 1 < dstlen) {
        if (src[i] == '%' && src[i + 1] && src[i + 2]) {
            int hi = hexval(src[i + 1]);
            int lo = hexval(src[i + 2]);
            if (hi >= 0 && lo >= 0) {
                dst[o++] = (char)((hi << 4) | lo);
                i += 3;
                continue;
            }
        }
        if (src[i] == '+') {
            dst[o++] = ' ';
            i++;
        } else {
            dst[o++] = src[i++];
        }
    }
    dst[o] = '\0';
    return 0;
}

int http_query_get(const char *query, const char *key, char *val, size_t vallen)
{
    size_t klen;
    const char *p;

    if (!query || !key || !val || vallen == 0) return 0;
    klen = strlen(key);
    p = query;

    while (*p) {
        const char *amp = strchr(p, '&');
        size_t seglen = amp ? (size_t)(amp - p) : strlen(p);

        if (seglen > klen && strncmp(p, key, klen) == 0 && p[klen] == '=') {
            char tmp[256];
            size_t vlen = seglen - klen - 1;

            if (vlen >= sizeof(tmp)) vlen = sizeof(tmp) - 1;
            memcpy(tmp, p + klen + 1, vlen);
            tmp[vlen] = '\0';
            http_url_decode(tmp, val, vallen);
            return 1;
        }
        if (!amp) break;
        p = amp + 1;
    }
    return 0;
}

/* ---------------- 请求接收与分发 ---------------- */

static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t n;

    if (cap == 0) return;
    n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

int http_server_serve_one(int listen_fd, http_route_fn route, void *ctx)
{
    int cfd;
    char buf[HTTP_REQ_MAX];
    size_t used = 0;
    char *hdr_end = NULL;
    char *line_end, *sp1, *sp2, *q;
    http_request_t req;
    int64_t deadline;

    cfd = accept(listen_fd, NULL, NULL);
    if (cfd < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
        return -1;
    }

    /* 读取请求头直到空行（\r\n\r\n），总超时 1 秒 */
    deadline = http_now_ms() + 1000;
    while (used < sizeof(buf) - 1) {
        struct pollfd pfd;
        int remain, wait_ms, rc;
        ssize_t n;

        remain = (int)(deadline - http_now_ms());
        if (remain <= 0) break;
        wait_ms = remain > 300 ? 300 : remain;

        pfd.fd = cfd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        rc = poll(&pfd, 1, wait_ms);
        if (rc < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (rc == 0) continue;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) break;

        n = recv(cfd, buf + used, sizeof(buf) - 1 - used, 0);
        if (n <= 0) break;
        used += (size_t)n;
        buf[used] = '\0';
        hdr_end = strstr(buf, "\r\n\r\n");
        if (hdr_end) break;
    }

    if (!hdr_end) {
        http_send_simple(cfd, 400, "text/plain; charset=utf-8", "bad request");
        close(cfd);
        return 0;
    }

    /* 解析请求行：METHOD TARGET HTTP/1.1 */
    memset(&req, 0, sizeof(req));
    line_end = strstr(buf, "\r\n");
    if (line_end) *line_end = '\0';

    sp1 = strchr(buf, ' ');
    if (!sp1) {
        http_send_simple(cfd, 400, "text/plain; charset=utf-8", "bad request line");
        close(cfd);
        return 0;
    }
    *sp1 = '\0';
    copy_str(req.method, sizeof(req.method), buf);

    sp2 = strchr(sp1 + 1, ' ');
    if (sp2) *sp2 = '\0';
    copy_str(req.target, sizeof(req.target), sp1 + 1);

    if (strcmp(req.method, "GET") != 0) {
        http_send_simple(cfd, 405, "text/plain; charset=utf-8", "method not allowed");
        close(cfd);
        return 0;
    }

    /* 拆分 path 与 query */
    q = strchr(req.target, '?');
    if (q) {
        *q = '\0';
        copy_str(req.query, sizeof(req.query), q + 1);
    }
    copy_str(req.path, sizeof(req.path), req.target);

    if (route && route(ctx, &req, cfd)) {
        /* route 已发送响应 */
    } else {
        http_send_simple(cfd, 404, "text/plain; charset=utf-8", "not found");
    }

    shutdown(cfd, SHUT_WR);
    close(cfd);
    return 0;
}
