# Git 上传前检查

这个目录已经按 GitHub 上传做过整理。

## 建议提交的内容

- 应用源码：`main/`
- Waveshare 板级适配：`boards/waveshare/esp32_s3_touch_amoled_1_75/`
- Board manager 生成 glue：`components/gen_bmgr_codes/`
- 小型音频资源：`spiffs/`
- SquareLine 工程：`squareline_project/`
- ESP-IDF 依赖锁定：`dependencies.lock`
- 本地 managed component 覆盖文件：`patches/managed_components/`
- 恢复脚本：`scripts/apply_managed_component_patches.sh`
- 文档：`README.md`、`README_CN.md`、`docs/WAVESHARE_PORT.md`

## 不建议提交的内容

- `build/`：构建产物，约 1.2GB
- `managed_components/`：ESP-IDF 依赖目录，约 835MB，可从 `dependencies.lock` 恢复
- 私钥、证书、`.env`、本地 IDE 配置

## 全新克隆后的构建流程

```bash
idf.py reconfigure
./scripts/apply_managed_component_patches.sh
idf.py build
idf.py -p /dev/cu.usbmodem83201 flash
```

## 首次上传命令

```bash
git init
git add .
git status
git commit -m "Port chatbot firmware to Waveshare ESP32-S3 Touch AMOLED"
git branch -M main
git remote add origin <your-github-repo-url>
git push -u origin main
```

上传前建议先运行 `git status --ignored`，确认 `build/` 和 `managed_components/` 出现在 ignored 列表里。
