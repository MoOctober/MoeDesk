# MoeDesk Bridge（Android 原生伴侣）
- Android Studio 打开此 android 文件夹，使用 JDK 17 / Android SDK 35 / Gradle 8.9 / AGP 8.7.3。同步 Gradle 后构建 debug APK。或在已配置 SDK 的终端执行 gradle assembleDebug。工程未包含 Gradle Wrapper，需安装 Gradle 或由 Android Studio 管理。
- 在手机上安装并打开应用，授予通知使用权（系统设置）。只读取 Android MediaSession 的歌名、歌手、播放位置和状态，不读取聊天通知正文。部分播放器没有开放媒体会话，或播放位置不准确。
- 填写板子在局域网中的 IPv4、管理口令，播放器包名可留空（优先正在播放的会话）。导入自己拥有或有权使用的 UTF-8 LRC。播放对应歌曲，等待当前歌名出现后点击绑定。再点击开始同步，必要时打开设备歌词页。若选错播放器，填写包名、重新启动同步并绑定。
- 歌曲变更后不自动套用旧歌词，显示元数据并提醒重新绑定。不下载、不破解、不同步音频，也不从第三方服务器取得歌词。
- 仅同一可信局域网（HTTP）；口令仅在进程内存，没有上传云端。Android 可能杀死服务或不允许授予通知使用权（侧载 APK 需在应用信息中允许受限设置，视系统而定）。断开后板端 20 秒超时。不承诺跨所有厂商持续后台运行。
- 停止同步请用“停止同步并清除”。P4 固件单发送者占用，切换来源请在网页控制台设置 Android / auto。当前来源占用或策略不允许会拒绝新帧（409）。
- 本次交付没有 Android SDK 或 javac，未打包 APK。纯 Java 测试位于根 tests/TestLrc.java，在有 JDK 的环境运行根 tools/test_p3.py。构建工作流已提供，尚未执行。Android API 参考：https://developer.android.com/reference/android/media/session/MediaSessionManager 与 https://developer.android.com/reference/android/media/session/PlaybackState 。
