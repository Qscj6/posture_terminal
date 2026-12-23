#include "hal/icm20608.h"
#include "common/log.h"

#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

/* 真实 ICM20608 后端（只编进 ARM 版） */

int icm20608_open(icm20608_t *dev)
{
    memset(dev, 0, sizeof(*dev));
    dev->fd = open("/dev/icm20608", O_RDWR | O_CLOEXEC);
    if (dev->fd < 0) {
        LOGE("icm20608: open /dev/icm20608 failed: %s", strerror(errno));
        return -1;
    }
    LOGI("icm20608: opened /dev/icm20608");
    return 0;
}

void icm20608_close(icm20608_t *dev)
{
    if (dev->fd >= 0) {
        close(dev->fd);
        dev->fd = -1;
    }
}

int icm20608_read_raw(icm20608_t *dev, int raw[7])
{
    int buf[7];
    ssize_t n;

    if (dev->fd < 0) return -1;

    memset(buf, 0, sizeof(buf));
    n = read(dev->fd, buf, sizeof(buf));
    if (n != 0) {
        /* 注意：正点原子驱动的 read 返回 0 才是成功（返回 28 反而不会出现） */
        return -1;
    }

    memcpy(raw, buf, sizeof(buf));
    return 0;
}
