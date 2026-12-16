# Christmas Observatory

![Christmas Observatory](website/01-cover.png)

Turn the crank to explore the Christmas Eve sky. Is that a spinning asteroid or Santa waving back? Zoom in all the way to add each of the 12 objects to your collection. Press the AI button to see what you’ve found. Requires the newer Drive & Generate crank module. For early prototypes, keep version 1.0.1.

[Watch the demo](website/02-demo.mp4) · [View the collection](website/04-discoveries.png) · [Release notes](website/changelog.md)

It’s Christmas Eve. A single lamp glows in the observatory. Through the telescope, you spot a tiny speck of light. A few turns of the crank bring a spinning asteroid into focus. The next speck is red, and it seems to be waving at you.

## Explore the night sky

1. **Turn the crank.** Once the opening animation ends, turn either way to zoom in. Your first turn sets the zoom direction for the rest of the session. Turn the other way to zoom out.
2. **Take a closer look.** Stop turning before you reach full zoom to hold the view. Each object appears in a slightly different spot. Some come into focus sooner than others.
3. **Return to the stars.** At full zoom, you can turn back right away or let go and watch the animation. When it ends, the crank turns back on its own and the view retraces your path.

## Your collection

Seven asteroids and five hidden surprises await you. Zoom all the way in on an object to replace its silhouette with a color illustration and a gold star. Press the **AI button** to view your collection. Your progress is saved even when you power off.

## Keep the crank clear

Keep hands and objects clear during automatic return. Opening the collection pauses the motor. Press the AI button again to go back. The crank may start moving again.

If the crank meets resistance, it pauses and makes a few brief attempts to resume. Once those attempts stop, you can turn it back by hand.

If the crank only twitches or turns in the zoom-in direction during automatic return, stop using automatic return and check that your drive board is compatible.

---

<details>
<summary>Developer guide · 开发与验证说明</summary>

这是面向 ESP-Mosaico 的 **GSP 1.5.1 观测应用**。观测逻辑和绘制使用 C，
由官方 `sim_bridge` 与模拟器执行，画面按 Mosaico 的 **480 × 480、RGB565** 目标运行。
设备通过左侧或右侧摇把的编码器控制缩放。Host 用鼠标模拟输入和回程。

工作区基于 `esp-mosaico-vibe` 的 `feat/add_educate_kit` 分支，基线提交为
[`701981c9e970aa304a671542339799837812e82a`](https://github.com/esp-mosaico/esp-mosaico-vibe/tree/701981c9e970aa304a671542339799837812e82a)。
应用保留在该工作区的 `projects/christmas_observatory`。当前 BSP 使用胡桃夹子也采用的
[`f7d0870`](https://github.com/esp-mosaico/esp-mosaico-bsp/tree/f7d0870cba885a694c73ec06ffa1869c11d05fa4)，
其中包含 `mosaico_drive_gen_set_drive_brake()`。单独复制应用时，需恢复工作区依赖及相对路径。

## 1.0.4 驱动板适配

此版本用于正向驱动使编码器原始计数增加的新版 Drive & Generate 模块。
`sdkconfig.application.defaults` 启用 `CONFIG_OBSERVATORY_REVERSE_MOTOR=y`。
请使用独立构建目录，并核对生成的配置。旧试制件的方向相反，不能按主板版本或 EEPROM
标识自动选用本版本。已实测的组合是 v1.2 主板、左侧 H2 和新版驱动板。
本版本保留最近八轮回程的本地诊断记录，见 [回程记录](components/app_crank/README.md#回程记录)。

## 启动预览

在已有的 Vibe 工作区根目录中，将本仓库克隆到应用目录。

```sh
git clone https://github.com/MacChu0315/mosaico-christmas-observatory.git projects/christmas_observatory
```

从 **vibe 工作区根目录**运行：

```sh
python mosaico.py project sim --project projects/christmas_observatory
```

Host 构建需要 Python 3.10+、CMake 3.20+、C11 编译器、zlib 开发库及完整的 GSP 1.5.1 组件。
已有 IDF 解析出的组件时，runner 会从应用的 `managed_components` 查找。
尚未安装 ESP-IDF 时，可将 `ESP_GSP_COMPONENT_DIR` 设置为完整的
[官方 GSP 1.5.1 源码树](https://github.com/espressif/esp-gsp/tree/472207a3d4892706a16f6bafee6c6e0384645d85)
的绝对路径，再运行同一命令；源码提交应为
`472207a3d4892706a16f6bafee6c6e0384645d85`，并包含 `tools/sim_bridge/`。
这条 Host 路径不要求先完成固件构建。

官方 runner 解析匹配的 `gspc 0.6.1` 与 `sim 1.5.1`，首次运行可能下载工具。
按终端提示打开交互预览。需要短时间无界面运行时，可使用：

```sh
python mosaico.py project sim --project projects/christmas_observatory --headless --duration 10
```

验收拖动、停手、彩蛋及回程时，保持原生后端入口；`--scene`、`--scene-only` 等静态
场景预览模式不执行应用的 C 交互逻辑。

## 构建设备应用

从 Vibe 工作区根目录运行，`IDF_PATH` 指向提交为
`7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe` 的 ESP-IDF 工作树。

```sh
build_runner=submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py
python3 "$build_runner" --idf-path "$IDF_PATH" --project projects/christmas_observatory doctor
python3 "$build_runner" --idf-path "$IDF_PATH" --project projects/christmas_observatory build
```

应用镜像生成在 `build/christmas_observatory.bin`。默认构建面向使用 retained Vibe Mode
的设备，System Update 沿用设备上的 bootloader。显式构建 bootloader 时仍会检查
`0x6000` 字节的空间上限。

## 怎么操作

进入应用后先播放一次约 7.5 秒的 B 版几何剪纸开场。深夜值守、平安夜日历和贴近目镜
依次叠化，最后衔接程序绘制的初始星空。开场中的摇动不计入观测。播放结束并取得
有效编码器读数后，摇柄开始控制倍率。

在设备上，断电后把一套 Drive & Generate 模块接到左侧或右侧，通电后自动识别。开场结束后的第一次有效转动决定放大的方向，
本次运行的后续各轮沿用该方向。重新进入应用时重新确定方向。
中途停手保持当前倍率。到顶后随时可以反摇退出，放手停稳后电机会接着退完。
若一直看彩蛋，演出结束且摇把静止后会自动回程。画面跟随实际反向位移缩小。
自动回程受阻时会先卸力，再短暂试转。连续受阻时可手动反摇回到起点，下一轮恢复自动回程。

首次发现固定为初版小行星。第二轮按 24% 的概率遇到圣诞老人，如果没有遇到，第三轮
必定出现。此后每个可抽取的轮次有 24% 的概率出现稀有彩蛋。每次稀有之后至少间隔
一轮普通小行星。七种石头和五种稀有彩蛋分别随机轮换，每组用完再重新抽取。

自然播放时，石头连续旋转，到顶停留 3.5 秒。圣诞老人先收礼物，随后察觉、对视和比耶，
回程才挥手。快速到顶时先补足整理礼物的动作，再展示至少 5 秒。
纸箱猫、蜗牛小行星和月亮饼干里的小老鼠各展示 7.5 秒，钓星星的宇航员展示 8 秒。

短按 AI 键打开 4 列 × 3 行的观测图鉴。每个目标第一次到达最大倍率时，剪影变为
彩色图案并显示英文名称和星标。图鉴仅使用英文，右上角显示收集进度。
设备自动保存进度，断电后保留。图鉴打开时暂停计时、缩放和电机，
再次按 AI 键回到原画面。若之前正在回程，摇把静止后可能继续转动。

Host 操作如下。

| 操作 | 当前行为 |
| --- | --- |
| 点击左上角 60 × 60 px 区域 | 模拟 AI 键打开或关闭图鉴。Host 仅保留本次运行的进度。 |
| 开场结束后上下拖动 | 第一次拖动的方向为放大。累计拖动 315 px 到达本轮最大倍率，可分多次完成。 |
| 中途松开鼠标 | 倍率保持。可将指针移回原处，再按住继续拖动。 |
| 达到最大倍率 | 开始演出，反向拖动可立即退出。 |
| 到顶后松开鼠标 | 演出结束后自动回程，已反摇退出时直接继续回程。 |
| 回程时按住鼠标并保持不动 | 模拟回程暂停，视野也停住；再次松开继续。 |
| 完成回程 | 视野回到起点，短暂停顿后开始下一轮。 |

Host 复现相同顺序可设置环境变量 `OBSERVATORY_SEED` 为非零 32 位整数。
星空放大和缩回都跟随模拟编码器的实际位移；回程计时本身不会推进视野。
鼠标松开只代表 Host 提供了明确的回程许可，不能据此推定真机能够可靠检测松手。

## 代码与素材

| 位置 | 职责 |
| --- | --- |
| `components/app_observation` | 与平台无关的观测状态：倍率、彩蛋次序、停留时间、回程目标。 |
| `components/app_telescope` | 播放开场并绘制观测画面，管理 GSP canvas、帧缓冲和平台回调。 |
| `components/app_telescope/art/opening` | B 版开场的三张 RGB565 画面。 |
| `components/app_telescope/host` | 原生 Host 入口，模拟鼠标输入、编码器和回程。 |
| `components/app_telescope/ui/main.json` | GSP 场景；构建生成的 bindings 与 bundle 留在构建目录。 |
| `components/app_display`、`components/app_config` | 保留设备显示适配与 Vibe Mode 共享配置入口。 |
| `components/app_crank` | 设备端左右接口识别、编码器采样、计数和单调时钟。 |
| `main` | 设备启动与依赖组装。 |
| `components/app_telescope/art/v7` | 12 组 24 fps 动画的无损数据、帧数及显示位置。 |
| `tools/discovery_assets.py` | 从原包导出播放数据，并在构建时嵌入安装副本。 |

首次启动时应用将动画按内容摘要写入 `/nand/observatory`，后续启动校验已有文件。
原包重新导出使用 `python3 tools/discovery_assets.py convert /path/to/Mosaico-Observatory-v7-Source-and-Video.zip`，
仅此导出步骤依赖 Pillow。设备构建需启用 NAND LittleFS 并关闭 `CONFIG_SPIRAM_XIP_FROM_PSRAM`，
旧构建目录沿用历史 sdkconfig 时请使用新的构建目录。

依赖方向为 `main -> app_telescope -> app_observation / ESP-GSP`，以及
`main -> app_display / app_config`。公共头文件放在各组件的 `include/` 中，
内部状态由组件持有；通过句柄、上下文和数值快照协作，避免跨组件全局变量和循环依赖。
第三方组件保留原名，通过工作区依赖和 override 管理，不直接修改 `managed_components/`。

用户配置继续使用 Vibe Mode 的公共共享信息入口。凭据不得进入源码、日志或界面；
配置缺失时保留 UI 与 Recovery，不擦除 NVS。详情见
[`app_config`](components/app_config/README.md) 和 [`AGENTS.md`](AGENTS.md)。
Git hooks、格式规则与项目检查见 [`tools/quality/README.md`](tools/quality/README.md)。

## 当前验收边界

本版用 ESP32-S31 应用固件和原生 GSP Host 验收画面与输入。设备端使用摇把
编码器和演出计时控制主动回程。力反馈仍待接入。
B 版开场用于进场展示，12 组动画在同一观测视野内演出。

原生验收截图、录屏和 Host 帧统计反映本次模拟器运行，不能代表 Mosaico 实机帧率、
内存余量、供电表现或回程手感。后续真机接入需要单独验证这些项目。

原型的运行记录、截图和复现命令见
[`validation/README.md`](validation/README.md)。

</details>
