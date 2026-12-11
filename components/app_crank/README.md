# app_crank

设备端的摇把输入与回程适配器。工作任务通过 BSP 的 `mosaico_module_drive_gen` 独占左侧 H2，
支持 EEPROM 描述无效的已知试制模块。有效描述仍须匹配 Drive & Generate 类型。

```c
ESP_ERROR_CHECK(app_telescope_create(ui, app_crank_platform(), &controller));
ESP_ERROR_CHECK_WITHOUT_ABORT(app_crank_start());
```

先创建控制器，再从设备启动任务调用一次 `app_crank_start()`。BSP 发现、采样和重连
都由后台任务负责。UI 回调读取已发布的累计计数和回程条件，从 `esp_timer_get_time()`
取单调时间，并向后台任务发布回程目标。控制器和后台任务都存活到设备重启。

第一次累计移动至少两个编码器计数时确定放大的方向，随后反转会缩小。开始时累计输入
为零。拔出或读数失败时保持最后一个有效位置；恢复后用新读数建立基准，避免画面跳变。
采样间隔为 10 ms。读数失败或超过 80 ms 没有新读数时，控制器继续显示上次的倍率。
发现超时为 800 ms，失败后间隔 500 ms 重试。

## 自动回程

演出播满、编码器在线且摇把静止至少 200 ms 后，后台任务按编码器反馈驱动回程。
静止窗口用于等待已有转动结束。回程期间离目标越近，占空比越低，实际反向位移决定
画面的缩放。在已测试的左侧 H2 模块上，电机 PWM 符号与原始编码器的方向相反。

初始调试设置为 8 kHz PWM、最高 240 千分比，占空比每次采样最多增加 20 千分比。
到位会切回 HARVEST。驱动时如果 250 ms 没有可辨认的反向位移、反向超速、受到正向
干预、超过 9 秒、读数失败或回程请求超过 160 ms 未刷新，立即清除输出。独立的
ESP Timer 每 10 ms 检查 60 ms 的电机工作任务期限，超时拉低左侧 H2 的 `DRIVE_CMD`。
检测到故障后，本轮和后续轮次仍可用手摇完成回程，主动输出须重启后才能重新启用。
每次持续回程记录一次 H2 控制脚与 PWM 引脚读数。日志中的 `VBUF` 是储能电容电压。
即使串口丢失日志，也可以用只读 RPC 读取当前计数、最后一次回程的起止计数、故障和引脚读数。

```sh
python3 mosaico.py iris rpc 0x4f42 1 --project projects/christmas_observatory --json
```
