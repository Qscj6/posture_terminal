#include "threads/input_thread.h"
#include "app.h"
#include "hal/input_dev.h"

#include <string.h>

/*
 * 输入线程：KEY0 + 电容触摸
 *   - 设备打开 / 自动探测 / MT-B 解析 / 坐标映射都在 hal/input_dev 里完成
 *     （ARM 版是真实驱动，host 版是键盘模拟 1/2/3/k）
 *   - 这里只把 HAL 的高层事件翻译成 app_event_t 投递到事件队列；
 *     事件队列的唯一消费者是 UI 线程
 */
void *input_thread_main(void *arg)
{
    app_t *app = (app_t *)arg;
    input_dev_t in;
    int has_key, has_touch;

    pthread_setname_np(pthread_self(), "input");

    if (input_dev_open(&in, app->cfg.touch_enable, app->cfg.touch_dev,
                       app->cfg.touch_swap, app->cfg.touch_flip_x,
                       app->cfg.touch_flip_y) != 0) {
        app_thread_ready(app, TID_INPUT, 0, "no input device");
        return NULL;
    }

    has_key = input_dev_has_key(&in);
    has_touch = input_dev_has_touch(&in);

    state_set_device(app, DEV_KEY0, has_key);
    state_set_device(app, DEV_TOUCH, has_touch);
    if (has_touch) {
        state_set_touch_name(app, input_dev_touch_name(&in));
    }

    LOGI("input: key0=%s touch=%s [%s]",
         has_key ? "ok" : "missing",
         has_touch ? "ok" : "missing",
         has_touch ? input_dev_touch_name(&in) : "-");

    app_thread_ready(app, TID_INPUT, 1,
                     has_touch ? (has_key ? "key0+touch" : "touch only")
                               : "key0 only");

    while (!app_is_stopping(app)) {
        indev_event_t ie;
        app_event_t ev;
        int rc = input_dev_wait(&in, &ie, 10);

        if (rc < 0) {
            LOGW("input: device lost");
            break;
        }
        if (rc == 0) continue;

        memset(&ev, 0, sizeof(ev));
        ev.ts_ms = app_now_ms();

        switch (ie.type) {
        case INDEV_EV_KEY0:
            ev.type = EV_KEY0;
            break;
        case INDEV_EV_TOUCH_DOWN:
            ev.type = EV_TOUCH_DOWN;
            ev.x = ie.x;
            ev.y = ie.y;
            break;
        case INDEV_EV_TOUCH_MOVE:
            ev.type = EV_TOUCH_MOVE;
            ev.x = ie.x;
            ev.y = ie.y;
            break;
        case INDEV_EV_TOUCH_UP:
            ev.type = EV_TOUCH_UP;
            ev.x = ie.x;
            ev.y = ie.y;
            break;
        default:
            continue;
        }

        state_post_event(app, &ev);
    }

    state_set_device(app, DEV_KEY0, 0);
    state_set_device(app, DEV_TOUCH, 0);
    input_dev_close(&in);
    LOGI("input thread exit");
    return NULL;
}
