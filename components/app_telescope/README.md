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
| `phase_changed` | 可选。在阶段切换时通知平台，快照仅在回调期间有效。 |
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
开场后第一次上下拖动决定放大方向，每像素 8 counts，默认 2520 counts 即累计 315 px 到顶。
中途松开保持倍率。到顶后反向拖动可立即退出，松开鼠标允许模拟回程。回程中按住不动即可暂停。
其计时和虚拟电机实现只编入 Host 后端。

左上角 60 × 60 px 模拟设备 AI 键，切换图鉴。设备在首次到顶时由后台任务把已发现的
目标写入 NVS 的 `observatory/seen_v1`，第 n 位对应枚举值 n，请保持编号稳定。
Host 使用内存记录。两端共用 `art/album.bin`。更新原画时在应用根目录运行
`python3 tools/compile_album.py /path/to/Mosaico-Observatory-v7-Source-and-Video.zip`
重新生成图鉴素材。英文文字已绘入素材，设备无需加载字体。生成脚本默认从
`/usr/share/fonts/opentype/noto` 读取 `NotoSerifCJK-Bold.ttc` 和 `NotoSansCJK-Bold.ttc`，
可用 `--fonts` 指定其他字体目录。

设备 CMake 显式编译控制器、渲染器与素材。设备入口使用
[`app_crank`](../app_crank/README.md) 读取左侧或右侧摇把的编码器，并在演出结束和摇把静止后回程。
状态模型的阶段、计数和时间约定见 [`app_observation`](../app_observation/README.md)。
原型的启动方法、操作和验收边界见[项目说明](../../README.md)。

## v7 动画

`art/v7` 保留 12 组动画的原始帧序、128 × 128 RGBA 画布、24 fps 时间基准和清单坐标。
相同姿态共用记录。每组开头和每隔最多 16 个不同姿态存储完整帧，其余可按字节差值压缩。
`discovery_decoder.c` 复用解码缓冲，按时间选择原帧。每轮用同一条路径控制目标的位置、
大小和显形进度。到顶后局部刷新矩形随本轮目标一起偏移，缩放时重绘星空。

设备启动任务在创建控制器前调用一次 `discovery_store_start()`。后台任务使用
`mosaico_nand_storage` 挂载现有卷，按文件验证和安装，校验通过后才将临时文件重命名。
工作任务独占文件操作，预取一组压缩数据进入 PSRAM。UI 只在解码时短暂借用缓存，
未就绪时直接读取固件中的同版本素材。资源任务和开场卡片存活至设备重启。
使用 `python3 mosaico.py iris rpc 0x4f42 2 --project projects/christmas_observatory --json`
检查已验证组数、当前缓存编号和缓存解码次数。
