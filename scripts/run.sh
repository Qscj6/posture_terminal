#!/bin/sh
# posture_terminal 启动脚本（部署在开发板 /opt/terminal/ 下）
# 用法：./run.sh [-x] [其他 posture_terminal 参数]
# 作用：如果 ko/ 下有内核模块且对应设备节点还不存在，先 insmod，再启动程序。
#       设备节点已存在（模块已加载）则跳过，不会重复 insmod。

cd "$(dirname "$0")" || exit 1
export PATH="/sbin:/usr/sbin:/bin:/usr/bin:$PATH"

# 停掉可能占用 /dev/fb0 的出厂 Qt 桌面
killall QDesktop >/dev/null 2>&1 || true

load_ko() {
    node="$1"
    mod="$2"
    if [ ! -e "$node" ] && [ -f "ko/$mod.ko" ]; then
        echo "[run.sh] insmod ko/$mod.ko"
        insmod "ko/$mod.ko" || echo "[run.sh] insmod $mod failed"
    fi
}

load_ko /dev/gpioled  gpioled
load_ko /dev/beep     beep
load_ko /dev/imx6uirq imx6uirq
load_ko /dev/icm20608 icm20608
load_ko /dev/ap3216c  ap3216c

exec ./posture_terminal "$@"
