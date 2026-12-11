# main：设备启动与依赖组装

`app_main()` 在设备启动时初始化 NVS、启动 Recovery，读取公共共享配置，
打开 UI bundle，准备显示和屏幕镜像，再创建 GSP 与 `app_telescope` 控制器。
这里不实现观测状态、绘图、彩蛋或摇把控制，不导出公共头文件。

应用依赖包括 `app_config`、`app_crank`、`app_display`、`app_telescope`，以及 Iris、Recovery、
bundle 加载、屏幕镜像、NVS 和日志等平台组件。第三方依赖版本与覆盖路径集中在
`idf_component.yml` 和工作区 CMake 配置中。

控制器使用 [`app_crank`](../components/app_crank/README.md) 的平台回调。UI 启动后
启动左侧 H2 采样任务，即使模块未连接也能显示星空。设备版尚未接入主动回程、制动及
松手判断。Host 的鼠标与虚拟电机适配器位于 `components/app_telescope/host`。

共享 Wi-Fi 配置通过 `app_config_load_wifi()` 和 Vibe Mode 的公共读取入口获取。
启动仅记录配置是否可用，随后清除临时凭据，不建立 Wi-Fi 连接。
缺失或无效配置不会阻止 UI 启动；不记录凭据、不读取私有命名空间、不擦除 NVS。
详细约定见 [`app_config`](../components/app_config/README.md)。

私有启动上下文仅保存不透明的 UI 与控制器句柄，当前设备生命周期持续到重启。
UI bundle 或显示初始化失败时保留已启动的 Recovery；其他不可恢复的初始化错误遵循
ESP-IDF 错误检查行为。未来加入退出流程时，必须先停止 GSP 应用回调分发，再清理
控制器，最后关闭 UI。

原生预览从 vibe 工作区的产品 CLI 启动，见[项目说明](../README.md)。
后续设备构建和更新也遵循工作区规定的工具与依赖版本；Host 录屏不能替代实机验收。
