# ESP32-S3 USB HID 探测固件（V0.1）

基于 ESP-IDF 官方示例 `examples/peripherals/usb/device/tusb_hid` 的副本（见源文件头部 SPDX 标识：Unlicense OR CC0-1.0）。

相对官方示例的改动：

- `sdkconfig.defaults`：按 ESP32-S3-N16R8 设置 16 MB Flash（`CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y`），并使能 `CONFIG_TINYUSB_HID_COUNT=1`；
- 其余逻辑保持官方示例：复合 HID 设备（键盘 + 鼠标），枚举后自动发送一次 `a` 键 + 鼠标方形轨迹；之后每按一次 BOOT（GPIO0）再发送一轮。

## 设备身份

- VID `0x303a` / PID `0x4004`，Manufacturer `TinyUSB`，Product `TinyUSB Device`（普通 HID，不是 Apple 触控板）
- 由 macOS 通用 HID 驱动处理（`AppleUserHIDEventDriver` / `AppleUserUSBHostHIDDevice`），不会出现 `AppleMultitouchTrackpadHIDEventDriver`

## 构建与烧录

```bash
. ~/esp/esp-idf/export.sh
cd firmware/esp32s3_hid_probe
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

> ⚠️ 该固件会实际向当前焦点窗口发送字符 `a` 并移动指针（约 2 秒的方形轨迹）。烧录前请把光标放到空白处/文本编辑器，不要停在重要文档上。

## 测试

验证方法、数据与结论见 [verification/v01/README.md](../../verification/v01/README.md)。
