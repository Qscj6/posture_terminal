#ifndef POSTURE_SIM_CTRL_H
#define POSTURE_SIM_CTRL_H

/*
 * host 仿真专用控制入口（只编进 make host 版本）：
 * 由 src/sim/input_dev_sim.c 的键盘触发，各 sim 后端实现，用于无开发板时演示联动。
 *   l -> 切换光照档位（normal 55 -> bright 120 -> dark 15，跨越自动主题 40/80 迟滞阈值）
 *   w -> 触发一次 PS 挥手脉冲（约 250ms）
 *   s -> 触发一次 IMU 晃动尖峰（约 250ms）
 */
void sim_icm20608_trigger_shake(void);
void sim_ap3216c_cycle_light(void);
void sim_ap3216c_trigger_wave(void);

#endif /* POSTURE_SIM_CTRL_H */
