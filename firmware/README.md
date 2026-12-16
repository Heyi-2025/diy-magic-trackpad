# 固件

| 工程 | 阶段 | 说明 |
|---|---|---|
| [`esp32s3_hid_probe/`](esp32s3_hid_probe/) | V0.1 | 官方 ESP-IDF TinyUSB HID 示例的副本（按 N16R8 改为 16 MB Flash），用于验证原生 USB 能向 Mac 输入按键与鼠标移动。普通键盘 + 鼠标，**不是**多点触控板。 |
| [`esp32s3_touch_probe/`](esp32s3_touch_probe/) | V0.2–V0.3d | 模拟 Magic Trackpad 2（`05AC:0265`）：原生驱动接管（光标 / 滚动 / 点击）、V0.3a 6 个合成手势、V0.3b–d 慢速三指（分段横向 / 分段纵向 / 长按连续）。 |

## 构建通用步骤

每个工程都可以独立构建（需要 ESP-IDF v6.x）：

```bash
. "$IDF_PATH/export.sh"
cd firmware/esp32s3_hid_probe
idf.py set-target esp32s3
idf.py build
```

`build/`、`managed_components/`、`sdkconfig` 为生成文件，不提交到仓库；板上配置写在各自的 `sdkconfig.defaults`。
