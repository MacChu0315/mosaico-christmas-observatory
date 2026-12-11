# 第一版 Host 验收 · 2026-12-11

本次实际运行官方 GSP 模拟器与原生 C 后端。用公开 `feed_pointer` 接口输入鼠标轨迹，
用公开 `screenshot` 接口采集画面，没有直接写入观测状态或用录制动画替代运行。

## 结果

| 检查 | 本次结果 |
| --- | --- |
| 官方产品 CLI 编译与无界面启动 | 通过；`observatory_backend` 与 bundle 构建成功，短运行正常退出。 |
| 小行星与 Santa 两轮 | 通过；每轮依次经历 OBSERVE → REVEAL → RETURN → SETTLE，回零后换轮。 |
| 中途松开 | 实际运行截图中倍率保持；核心测试同时验证计数不变时倍率不变。 |
| 到顶演出与许可 | 按住指针超过演出时间，仍未进入回程；松开后才进入回程。 |
| 回程中暂停 | 按住指针后模拟编码器停止，视野保持；再松开继续缩回。 |
| 原生 Canvas | 实际截图呈现成功；后端无 `queued Canvas frame rejected` 或清理失败日志。 |
| 核心逻辑 | 7 组行为测试通过；严格 C11 编译无警告，ASan / UBSan 通过。 |
| 资源再生成 | 从源图重新导出后，12 帧 PNG、RGBA C 数组与 canvas 文件的 SHA-256 一致。 |
| 项目默认质量检查 | 通过；详见 `quality.txt`。 |

录屏为 `observatory_host.mp4`，480 × 480，约 34.5 秒。按实际采集时间编码，未加速、
未补帧；截图采样率约 7.6 fps。同期后端在约 35 秒内提交 287 帧，无帧池耗尽。
这些是当前 Host、传输和录制环境的记录，**不能代表真机帧率，也没有达到 30 fps 的实测证据**。

中途停留两帧之间仅 49 / 230400 个像素变化，回程暂停两帧之间为 195 / 230400；
变化来自星点微闪和小行星姿态，星空位置未继续推进。两轮后回零图与起始图只差 56 个像素。
这项图像对照补充人工检查，不代替编码器/状态测试。

`native-backend.txt` 保存实际阶段日志，`native-events.json` 保存录制时的操作时序；
`screenshots/` 包含初始、停手、两种彩蛋、回程和复位的原生截图。
`native-build.txt` 与 `core-tests.txt` 保存构建及核心检查记录。

## 版本

- Vibe：`feat/add_educate_kit`，`701981c9e970aa304a671542339799837812e82a`。
- BSP：`b17251faaa9ef904c8d8ad010759c63ff1f73ad0`。
- Utils：`f58f4f9e5363f908b17a8e1ea8fdf4dd77561ef1`。
- GSP：1.5.1，`472207a3d4892706a16f6bafee6c6e0384645d85`；GSPC 0.6.1；sim 1.5.1。
- Linux x86_64 原生环境，CMake 3.31.10，C11 编译器。

## 复现

先从 vibe 根目录运行 README 中的 `mosaico.py project sim` 命令完成构建。
然后在本应用目录运行：

```sh
python tools/record_host.py --gsp-root /absolute/path/to/esp-gsp-1.5.1 --output /absolute/path/to/new-evidence
```

脚本默认使用官方工具缓存中的 sim；可通过 `--sim` 指定已安装的匹配版本。
安装了 FFmpeg 时自动将原生截图按实际时间编码成 MP4；没有 FFmpeg 仍保留截图与日志。
脚本需与本版 `build-sim/observatory_backend-Release.json` 配合。

核心测试独立于 GSP，可在本应用目录执行：

```sh
gcc -std=c11 -Wall -Wextra -Werror -pedantic \
    -Icomponents/app_observation/include \
    components/app_observation/app_observation.c tests/test_observation.c \
    -o /tmp/test_observation
/tmp/test_observation
```

## 尚未验证

没有执行 ESP-IDF 固件构建、烧录或真机试验。设备入口当前传入 NULL 平台回调，
不会读取真实摇把或驱动电机。真实供电、帧率、堆与 PSRAM 余量、编码器正负方向、
回程控制和松手判定都需在设备接入阶段验证。Host 的按下/松开状态不能替代这些输入。

ASan 运行时因环境限制关闭 LeakSanitizer（`detect_leaks=0`）；没有宣称完成泄漏检测。
本次没有设备的 `build/compile_commands.json`，未运行依赖该文件的手动固件 cppcheck。
开场漫画、驯鹿、随机彩蛋与音效不在本版中。
