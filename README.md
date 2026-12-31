# MoeDesk

面向 Waveshare ESP32-S3-RLCD-4.2 的黑白桌面信息屏。用实体按键切页，在局域网网页中调整首页、管理 SD 卡、同步歌词和查看电脑状态。

**P11.6** · 固件源码 `0.23.0-p11.6` · 400 × 300 横屏 · 1-bit · ESP-IDF

| 星光时钟 | 工作看板 | 网络监控 |
| --- | --- | --- |
| ![星光时钟](previews/p101/homeG.png) | ![工作看板](previews/p101/work.png) | ![网络监控](previews/p101/network.png) |

上图是工程自带的渲染示例。P11.6 还支持在 G 首页叠加 SD 壁纸，独立拖动时间、日期和状态栏。

## 先体验网页

在项目根目录用 Python 3.10 或更高版本运行下列命令。生成控制台只用 Python 标准库。

```sh
python tools/build_offline.py
```

打开生成的 `P6-离线体验.html`。模拟模式不会连接开发板。Windows 和 Android 下载包由客户端源码自动生成。

## 安装到设备

1. 准备 [硬件清单](HARDWARE.txt) 对应的开发板，打开 ESP-IDF 5.5 终端。升级已有设备请先导出完整配置并备份 SD 卡。
2. 在项目根目录运行以下命令。已有设备先核对分区表，保留 NVS，不执行整片擦除。

```sh
idf.py set-target esp32s3
idf.py build
idf.py size
idf.py flash monitor
```

3. 首次启动时连接设备的配置热点，在浏览器打开 `http://192.168.4.1`，设置管理口令和 2.4 GHz Wi-Fi。后续使用设备的局域网地址。
4. 可选安装 [Windows Agent](windows/README.md) 或 [Android Bridge](android/README.md)。Windows 运行 `windows/run.bat`，配对 USB，填写备用 IPv4 后可在 USB 中断时经 Wi-Fi 同步。
5. 新卡可复制 [SD-Ready](SD-Ready) 中的文件至根目录。已有内容请用控制台的合并更新，保留自定义记录。

首次构建会在配置阶段生成控制台。若只修改了客户端或模板，可运行 `idf.py reconfigure` 后重新构建。OTA 只选择可信的 `build/moedesk.bin`，切勿上传整盘镜像。详见 [使用、升级与验收](docs/usage.md)。

## 工程结构

| 路径 | 用途 |
| --- | --- |
| [main](main) 与 [components/rlcd](components/rlcd) | 固件、设备服务、屏幕驱动和字库 |
| [console/src](console/src) | 控制台 HTML 和 JavaScript 源模板 |
| [console](console) 与 [web](web) | 样式、歌词模块、预览渲染与模拟器 |
| [windows](windows) 与 [android](android) | 桌面 Agent 和移动端 Bridge |
| [offline_content](offline_content) 与 [SD-Ready](SD-Ready) | 离线推荐库和 SD 初始资源 |
| [tests](tests) 与 [tools](tools) | 主机测试、资源生成、构建工具 |
| [docs/history](docs/history) | 过往设计与验收记录，可能描述已移除的功能 |

## 开发与发布

查看 [贡献指南](CONTRIBUTING.md)、[更新记录](CHANGELOG.md) 和 [持续集成配置](.github/workflows/build.yml)。主机测试不能代替真实面板、Windows 驱动和 OTA 硬件验收。

## 隐私与授权

控制台使用局域网 HTTP，仅在可信网络中使用。不要将管理端口开放到互联网。在线歌词匹配会发送曲目信息，AI 和天气服务会向配置的提供商发送请求。上传日志、配置或截图前请阅读 [安全说明](SECURITY.md)。

第三方字体和素材见 [来源与授权](NOTICE.md)。当前未为项目自有代码指定统一开源许可。
