# app_crank

设备端的摇把输入适配器。工作任务通过 BSP 的 `mosaico_module_drive_gen` 独占左侧 H2，
支持 EEPROM 描述无效的已知试制模块。有效描述仍须匹配 Drive & Generate 类型。
工作任务保持 BSP 默认的 HARVEST（发电）模式。

```c
ESP_ERROR_CHECK(app_telescope_create(ui, app_crank_platform(), &controller));
ESP_ERROR_CHECK_WITHOUT_ABORT(app_crank_start());
```

先创建控制器，再从设备启动任务调用一次 `app_crank_start()`。BSP 发现、采样和重连
都由后台任务负责。UI 回调只读已发布的累计计数，从 `esp_timer_get_time()` 取单调时间，
始终返回未获回程许可。控制器和后台任务都存活到设备重启。

第一次累计移动至少两个编码器计数时确定放大的方向，随后反转会缩小。开始时累计输入
为零。拔出或读数失败时保持最后一个有效位置；恢复后用新读数建立基准，避免画面跳变。
采样间隔为 10 ms，发现超时为 800 ms，失败后间隔 500 ms 重试。
