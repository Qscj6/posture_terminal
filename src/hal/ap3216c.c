#include "hal/ap3216c.h"
#include "common/log.h"

#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

/* 真实 AP3216C 后端（只编进 ARM 版） */

int ap3216c_open(ap3216c_t *dev)
{
    memset(dev, 0, sizeof(*dev));
    dev->fd = open("/dev/ap3216c", O_RDWR | O_CLOEXEC);
    if (dev->fd < 0) {
        LOGW("ap3216c: open /dev/ap3216c failed: %s", strerror(errno));
        return -1;
    }
    LOGI("ap3216c: opened /dev/ap3216c");
    return 0;
}

void ap3216c_close(ap3216c_t *dev)
{
    if (dev->fd >= 0) {
        close(dev->fd);
        dev->fd = -1;
    }
}

int ap3216c_read_raw(ap3216c_t *dev, uint16_t *ir, uint16_t *als, uint16_t *ps)
{
    int16_t buf[3];
    ssize_t n;

    if (dev->fd < 0) return -1;

    memset(buf, 0, sizeof(buf));
    n = read(dev->fd, buf, sizeof(buf));
    if (n != 0) {
        /* 驱动约定：read 返回 0 才是成功 */
        return -1;
    }

    *ir  = (uint16_t)buf[0];
    *als = (uint16_t)buf[1];
    *ps  = (uint16_t)buf[2];
    return 0;
}
