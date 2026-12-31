# 参与开发

从 main 创建独立分支，每个提交只处理一个主题。报告问题时附系统、硬件、版本、重现步骤与预期结果。涉及屏幕的改动请附去除个人信息的 400 × 300 预览。

## 本地检查

推荐在 Linux 或 WSL 中准备 GCC、Node.js、Python 3.10+、JDK 17、libcjson1 与 Noto CJK 字体。在独立的 Python 虚拟环境中运行以下命令。

```sh
python -m pip install -r windows/requirements.txt
npm install --no-save --package-lock=false @napi-rs/canvas@0.1.100
python tools/check.py
git diff --check
```

测试入口会先生成控制台。单独执行旧测试前先运行 `python tools/build_offline.py`。Java 不可用时部分 Android 互操作测试会跳过。ESP-IDF、Android APK 和 Windows 客户端分别构建。

## 维护约定

- 使用 UTF-8。遵循 .editorconfig。C 使用 .clang-format 的约定。Python 优先每行一条语句，避免在 UI 线程等待设备。前端保持原生 JavaScript，处理设备错误与离线模式。
- 编辑 console/src 下的模板。禁止手改生成的 console/index.html 和 console/app.js。新增需要分发的客户端文件时同步修改 tools/client-files.json。
- 修改屏幕布局时同步更新固件和 web/preview-core.js。保持 1-bit 帧为 15000 字节。修改持久化格式时提供迁移测试。
- 修改离线条目时同步 SD-Ready 副本和清单。不要提交设备导出、日志、密钥、构建产物或未获许可的素材。
- 发布前核对固件分区、升级回退、USB 与 Wi-Fi 切换、SD 读写和掉电恢复，并记录未完成的验证。
