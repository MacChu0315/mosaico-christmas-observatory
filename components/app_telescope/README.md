# app_telescope

负责把观测状态绘制为 480 × 480 RGB565 画面，并提交到 GSP canvas。
组件依赖公共 ESP-GSP API 和 `app_observation`，不直接访问 BSP、FreeRTOS、
编码器或电机。`sky_renderer.c` 与 `art/` 是组件内部实现；`ui/main.json` 定义场景，
生成的 bindings 和 bundle 留在构建目录。

## 平台接口

`app_telescope_platform_t` 将输入、回程控制和时钟留给平台适配器：

| 回调 | 约定 |
| --- | --- |
| `sample_encoder` | 返回带方向的累计 `int64_t` 编码器计数及明确的回程许可。前进为正；采样失败时本轮保持原计数并禁止主动回程。 |
| `command_return` | 接收是否允许主动回程及当前目标计数。只有成功采样、许可有效且模型处于 `RETURN` 时才启用。 |
| `clock_ms` | 返回单调递增的毫秒时间；没有该回调时按控制器更新间隔推进时间。 |

这些回调在 UI 所属循环中执行，应保持非阻塞。控制器复制回调表，但不拥有 `ctx`
指向的对象；平台上下文必须活到控制器清理完成。传入 `NULL` 平台接口会禁用输入与输出，
不会自动寻找设备驱动，也不会把停转解释为松手。

```c
app_telescope_handle_t controller = NULL;
esp_gsp_err_t err = app_telescope_create(ui, &platform, &controller);
/* 成功后，ui 与 platform.ctx 必须保持有效，直到控制器完成清理。 */
```

## 所有权与生命周期

控制器借用 `ui`，持有观测模型、渲染器、GSP timer 和三个可复用帧缓冲。
每个提交中的帧由 GSP 释放回调归还；没有可用帧时跳过本次提交。
`app_telescope_read()` 返回数值快照，包括观测状态、最后一个错误和提交/跳帧计数。
这些统计只描述当前运行后端。

每个新建的控制器先用同一个 canvas 播放一次 [B 版开场](art/opening/README.md)。播放期间
观测时间停在零，控制器始终要求停止主动回程。最后 1200 ms 显示 `sky_renderer_frame()`
绘出的初始星空，结束时用新采样建立摇柄基准。若暂时读不到编码器，保持初始星空直到读数有效。

创建时输出句柄必须初始化为 `NULL`；重复创建到非空句柄会失败。
创建、读取和清理由同一所有者串行调用，不支持 ISR 或并发访问。
清理前先停止应用回调分发，再调用 `app_telescope_destroy()`，最后关闭借用的 GSP UI。
清理失败会保留句柄和资源，供调用者重试；成功后句柄置为 `NULL`。
不要在控制器仍保留回调或提交中帧时提前释放 UI 或平台上下文。

## Host 与设备边界

`host/platform_pc.c` 通过官方 GSP `sim_bridge` 运行同一控制器和观测模型，
用鼠标向上拖动模拟计数：每像素 8 counts，默认 2520 counts 即累计 315 px 到顶。
中途松开保持倍率；到顶演出后，松开鼠标显式允许模拟回程。回程中按住不动即可暂停。
其计时和虚拟电机实现只编入 Host 后端。

设备 CMake 显式编译控制器、渲染器与素材。设备入口使用
[`app_crank`](../app_crank/README.md) 读取左侧 H2 编码器，并在演出结束和摇把静止后回程。
状态模型的阶段、计数和时间约定见 [`app_observation`](../app_observation/README.md)。
原型的启动方法、操作和验收边界见[项目说明](../../README.md)。

四组彩蛋使用 `assets/source/discoveries_b_v2` 的图集。`tools/discovery_assets.py`
按图集顺序逐帧导出 128 × 128 RGBA，保留透明边与中心锚点，输出到 `art/discoveries`。
`discovery_animation.c` 根据观测阶段选择姿态。动画计时只影响姿态，回程缩放仍由编码器决定。
更换图集后运行 `python3 tools/discovery_assets.py convert`，再用原生预览检查效果。
先前的美术原图与导出程序 `tools/compile_art.py` 用于复现旧版素材。
