# posture_terminal

<p align="center">
  <b>基于 I.MX6ULL 的多传感器姿态监测与体感交互终端</b><br>
  纯 C99 · 零第三方图形库 · 5 线程实时架构 · 自研中文点阵字库 · 内嵌 HTTP 监控页 · HAL 双后端（ARM 实机 / PC 仿真）
</p>

<p align="center">
  <img alt="Language" src="https://img.shields.io/badge/Language-C99-00599C?style=flat-square">
  <img alt="Platform" src="https://img.shields.io/badge/Platform-I.MX6ULL%20Linux%204.1.15-2EA44F?style=flat-square">
  <img alt="Graphics" src="https://img.shields.io/badge/UI-Framebuffer%20Double--Buffer-F97316?style=flat-square">
  <img alt="Dependencies" src="https://img.shields.io/badge/Dependencies-Zero%203rd--Party-6366F1?style=flat-square">
</p>

---

## 项目简介

`posture_terminal` 是一套面向嵌入式 Linux（NXP I.MX6ULL + 7 寸 1024×600 RGB LCD）的多传感器融合监测与体感交互终端应用。项目不依赖 Qt、LVGL、FreeType 或 cJSON 等任何第三方库，全部基于 POSIX 线程、Linux 设备节点与 `/dev/fb0` 显存用纯 C99 实现，覆盖 **传感器采集 → 姿态解算与事件判定 → 双缓冲中文 GUI → 体感物理游戏 → 局域网 HTTP 实时监控与远程控制** 完整链路。

为提升跨平台开发与回归测试效率，项目引入了 **HAL（硬件抽象层）双后端架构**：同一份业务与界面代码可通过 `make` 编译为 ARM 实机程序，也可通过 `make host` 编译为 x86 Linux 仿真程序，无需开发板即可完成 24 项核心单元测试、键盘全功能交互、BMP 画面导出与 HTTP 接口联调。

---

## 实机运行效果

已在正点原子 ALIENTEK I.MX6ULL ALPHA V2.0（Linux 4.1.15 + 7 寸 1024×600 电容触摸屏）上完成全部 5 个内核驱动与 8 类外设实机闭环验证，双缓冲稳定 **30fps**，5 线程启动握手约 **0.19s**。

| 姿态监测页（50Hz 六轴姿态仪 + 128 点波形） | 体感滚球页（五关 60Hz 固定步长物理） |
| :---: | :---: |
| ![姿态监测页实拍](assets/monitor_page.jpg) | ![体感滚球页实拍](assets/game_page.jpg) |

| 系统状态页（8/8 设备全在线 · EP0820M09 触摸） | 局域网浏览器 HTTP 实时监控与远程控制 |
| :---: | :---: |
| ![系统状态页实拍](assets/system_page.jpg) | ![HTTP 监控页截图](assets/web_monitor.png) |

---

## 核心特性

- **零依赖自研图形与中文引擎**：直接 `mmap` 映射 `/dev/fb0` 并开辟 2.4MB 内存后备缓冲（支持 `line_length` 行对齐拷贝防撕裂）；内置 `gfx` 软件绘图原语、149 字 16×16 宋体点阵子集（约 5KB，UTF-8 解码 + 二分查找）与 5×7 放大 ASCII 混排，支持日/夜间双调色板。
- **五线程并发与单一设备所有权**：`sensor`（50Hz IMU + 10Hz 光感）、`input`（10ms 轮询触摸与按键）、`ui`（30fps 渲染 + 唯一事件消费者）、`feedback`（独立声光时序引擎）、`http`（8080 端口服务）。每个 `/dev` 设备节点仅归属单一线程，访问无需加锁。
- **解耦通信与统一命令入口**：
  - 连续传感器数据走**共享快照**（短临界区值拷贝，50Hz 采样与 30fps 显示解耦不积压）；
  - 离散交互动作走 **32 容量环形事件队列**（满丢最旧并统计 `ev_overflow`，生产者永不阻塞）；
  - 触摸按钮、硬件按键 `KEY0` 与网页 `/api/control` 指令全部统一汇入 `ui_apply_command()`，多端状态与行为严格一致。
- **多传感器算法与实机工程调优**：
  - **ICM20608（SPI）**：上电/手动 10 帧零偏校准、`atan2` 姿态角解算、可配置轴映射（`-x/-y/-s`）、`|mag - 1g| > 0.6g` 连续 2 拍 + 2s 冷却晃动报警；
  - **AP3216C（I2C）**：40/80 双阈值迟滞昼夜主题切换 + 基线 EMA 追踪挥手切页；针对实机屏下安装反光干扰，默认锁定夜间主题并关闭挥手防误触，保留实时读数并支持 `--auto-theme`/`--wave` 或网页一键开启；
  - **电容触摸（evdev MT-B）**：自动探测常见触摸芯片及 `EP0820M09`，基于 `EVIOCGABS` 自动映射坐标并支持翻转/交换校正。
- **五关体感重力滚球**：30fps 渲染循环内采用 **60Hz（16.67ms）时间累加器** + 4 子步圆-矩形碰撞检测，完整保留物理手感与防穿透特性；支持吃星、陷阱、过关/通关横幅及切页自动暂停。
- **极简内嵌 HTTP 服务器**：单连接非阻塞 `poll` 服务，内置单页中文监控前端（500ms 轮询、Canvas 60s 姿态曲线、13 个远程控制按钮）、`/api/status` 实时 JSON 与 `/api/control` 控制接口。

---

## 系统架构

### 硬件外设连接
![系统硬件框图](assets/hw_block.png)

### 分层软件架构与 HAL 双后端
![软件总体架构图](assets/sw_arch.png)

### 五线程协作与通信数据流
![五线程模型与四种通信机制图](assets/thread_comm.png)

### 核心状态机（自动主题迟滞 · 挥手识别 · 体感滚球）
![状态机示意图](assets/state_machines.png)

---

## 目录结构

```text
posture_terminal/
├── Makefile                  # make（ARM 交叉编译）/ make host（PC 仿真）/ make install
├── scripts/
│   └── run.sh                # 开发板一键启动脚本（补 PATH、停 QDesktop、按需 insmod）
├── tools/
│   ├── font_chars.txt        # 149 字中文点阵清单
│   ├── gen_font_zh16.ps1     # Windows PowerShell 宋体 16x16 点阵字库生成脚本
│   └── test_glyph.ps1
├── assets/                   # 架构框图与实机运行照片
└── src/
    ├── main.c / app.c        # 参数解析、5 线程生命周期、启动握手与优雅退出
    ├── selftest.c            # 24 项核心状态机与事件队列自检（--selftest）
    ├── common/               # 线程安全时间戳日志
    ├── core/                 # types / state（快照+事件队列）/ feedback（声光模式表）
    ├── hal/                  # ARM 真实硬件后端（fb0/icm20608/ap3216c/gpio/evdev）
    ├── sim/                  # x86 PC 仿真后端（虚拟传感器/键盘模拟/BMP 导出）
    ├── threads/              # sensor_thread / input_thread / http_thread
    ├── net/                  # http_server / http_api / web_page（内嵌前端）
    └── ui/                   # gfx / font_zh16 / theme / 三页 UI / ui.c
```

---

## 快速开始

### 1. PC 主机仿真编译与自检（无需开发板，Ubuntu / Linux）

```bash
# 编译主机仿真版（链接 src/sim/*.c）
make host -j4

# 运行 24 项核心断言自检（应输出 SELFTEST PASS）
./posture_terminal_host --selftest

# 前台交互运行（终端按键模拟操作，浏览器访问 http://127.0.0.1:8080/）
./posture_terminal_host -x
```

**仿真键盘映射**：
- `1` / `2` / `3`：切换「监测 / 体感 / 系统」页面
- `Space`：点击内容区中心（体感页开始/继续/重开）
- `k`：模拟 `KEY0`（切页 / 体感页下一关）
- `l` / `w` / `s`：模拟 AP3216C 光照档位变化 / 挥手脉冲 / IMU 晃动尖峰
- `z` / `x` / `c`：点击系统页底部按钮（重新校准 / 测试蜂鸣器 / 测试红灯）
- 每 15 帧自动导出 1024×600 画面至当前目录 `sim_frame.bmp`

### 2. ARM 交叉编译与开发板部署

```bash
# 交叉编译（需提前配置 arm-linux-gnueabihf-gcc）
make clean && make -j4

# 可选：部署至 NFS 根文件系统（默认 NFS_ROOT=$(HOME)/linux/nfs/rootfs）
sudo make install NFS_ROOT=/path/to/nfs/rootfs

# 开发板串口执行一键启动（自动加载 ko/*.ko 并启动终端）
cd /opt/terminal
./run.sh -x
```

---

## 常用启动参数

| 参数 | 默认值 | 说明 |
|---|---|---|
| `-x` / `-y` / `-s` | `-x`（实机） | IMU 加速度 X/Y 轴反转与 XY 轴交换 |
| `--fps <N>` | `30` | UI 刷新目标帧率 |
| `--http-port <PORT>` / `--no-http` | `8080` | HTTP 监听端口 / 关闭 HTTP 服务 |
| `--theme-night` / `--theme-day` / `--auto-theme` | 固定夜间 | 启动主题模式（`--auto-theme` 开启光感自动切换） |
| `--als-night <N>` / `--als-day <N>` | `40` / `80` | 自动主题双阈值迟滞区间 |
| `--wave` / `--no-wave` | 默认关闭 | 启用 / 关闭 AP3216C 接近挥手切页 |
| `--ps-delta <N>` | `60` | 挥手判定相对基线增量 |
| `--touch-dev <PATH>` | 自动探测 | 指定触摸 evdev 节点（如 `/dev/input/event1`） |
| `--touch-swap` / `--touch-flip-x` / `--touch-flip-y` | 关闭 | 触摸坐标轴交换与方向翻转 |
| `--selftest` | — | 运行 24 项无硬件自检后退出 |

---

## HTTP 接口说明

程序运行后默认在 `:8080` 提供以下接口：

- `GET /`：内嵌中文实时监控与远程控制单页
- `GET /api/status`：返回当前姿态、光感、游戏状态、帧率、事件统计与 8 类设备在线状态的 JSON
- `GET /api/control?cmd=<CMD>[&arg=<ARG>]`：远程控制指令（投递 `EV_WEB_CMD` 由 UI 线程统一执行）
  - `cmd=next`：切换下一页
  - `cmd=page&arg=monitor|ball|system`：跳转到指定页面
  - `cmd=theme&arg=auto|day|night`：切换主题模式
  - `cmd=calibrate`：触发 IMU 零偏重新校准
  - `cmd=game&arg=start|pause|reset`：控制体感滚球游戏
  - `cmd=beep` / `cmd=led`：触发板载蜂鸣器 / LED0 红灯自测

---

## 扩展中文点阵字库

屏幕中文来自 `src/ui/font_zh16.c`（149 个常用 16×16 汉字，约 5KB）。如需新增界面汉字：
1. 将新汉字追加到 `tools/font_chars.txt`；
2. 在 Windows 下执行：
   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\gen_font_zh16.ps1
   ```
3. 重新编译即可。
