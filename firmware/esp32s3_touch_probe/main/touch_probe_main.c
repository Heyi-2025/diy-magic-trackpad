/*
 * V0.2 触控识别验证固件：ESP32-S3 模拟 Apple Magic Trackpad 2 (USB, 05AC:0265)
 *
 * 目的：研究 macOS 对多触点 HID 报告的匹配。做法是逐字节复刻真实 MT2 的
 * USB 身份 + Trackpad 报告描述符 + Actuator 接口 + Apple 私有 Feature 报告，
 * 观察 AppleMultitouchTrackpadHIDEventDriver 是否接管，以及合成触摸能否产生实际动作。
 *
 * 参考资料：开源项目 bt2usb（timothyb89/bt2usb）的 mt2.rs 与项目笔记
 * （真实 MT2 抓包得到的描述符、模板、Feature 数据）。
 *
 * 行为：
 *  - 上电枚举为 "Apple Inc. Magic Trackpad"（VID 05AC / PID 0265 / bcdDevice 0871）
 *  - 接口 0：HID Trackpad（报告描述符 110 字节，与真实 MT2 接口 1 相同）
 *  - 接口 1：HID Actuator（报告描述符 38 字节，OUT 报告 0x53 仅记录）
 *  - 等 macOS 发 SET Feature(0x02)={0x01} 进入多触点模式后 1 秒，自动做一次
 *    单指右滑（合成触摸应移动光标）。之后每按一次 BOOT 键依次：
 *    #1 单指右滑、#2 双指上下滚、#3 单指左滑。未进入多触点模式时按 BOOT 走鼠标兼容报告。
 *  - 调试日志可通过 HID Feature 0xEE 读回（先 SET 0xEF 写 2 字节偏移，再 GET 0xEE）。
 *    用 tools/mt2_log.py 读取。
 */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "class/hid/hid_device.h"
#include "driver/gpio.h"
#include "esp_system.h"
#include "soc/rtc_cntl_reg.h"

#define APP_BUTTON GPIO_NUM_0

static const char *TAG = "touch_probe";

/* ---------------- 调试日志（Feature 0xEE / 0xEF 读回） ---------------- */
#define LOG_CAP 8192
static char s_log[LOG_CAP];
static int s_log_len;
static int s_log_off;
static portMUX_TYPE s_log_mux = portMUX_INITIALIZER_UNLOCKED;

static void dbg(const char *fmt, ...)
{
    char tmp[176];
    int pre = snprintf(tmp, sizeof(tmp), "[%lu] ", (unsigned long)(xTaskGetTickCount() * portTICK_PERIOD_MS));
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp + pre, sizeof(tmp) - pre, fmt, ap) + pre;
    va_end(ap);
    if (n <= 0) return;
    if (n > (int)sizeof(tmp) - 1) n = (int)sizeof(tmp) - 1;
    portENTER_CRITICAL(&s_log_mux);
    if (s_log_len + n + 1 < LOG_CAP) {
        memcpy(s_log + s_log_len, tmp, n);
        s_log_len += n;
        s_log[s_log_len++] = '\n';
    }
    portEXIT_CRITICAL(&s_log_mux);
}

/* ---------------- USB 身份 ---------------- */
static const tusb_desc_device_t mt2_device_desc = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0,
    .bDeviceSubClass = 0,
    .bDeviceProtocol = 0,
    .bMaxPacketSize0 = 64,
    .idVendor = 0x05AC,
    .idProduct = 0x0265,
    .bcdDevice = 0x0871,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

static const char *mt2_strings[6] = {
    (const char[]){0x09, 0x04},
    "Apple Inc.",
    "Magic Trackpad",
    "ESP32S3MT2PROBE",
    "Magic Trackpad",
    "Magic Trackpad Actuator",
};

/* ---------------- 报告描述符（真实 MT2 抓包，逐字节） ---------------- */
#define TRACKPAD_REPORT_DESC_LEN 110
static const uint8_t trackpad_report_desc[TRACKPAD_REPORT_DESC_LEN] = {
    // === Collection 1: Mouse (Generic Desktop / Mouse) ===
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01,
    0x85, 0x02, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01,
    0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31,
    0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
    0x95, 0x04, 0x75, 0x08, 0x81, 0x01, 0xC0, 0xC0,
    // === Collection 2: Digitizer Touch Pad (vendor data) ===
    0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x06, 0x00, 0xFF, 0x09,
    0x0C, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x10,
    0x85, 0x3F, 0x81, 0x22, 0xC0,
    // === Collection 3: Vendor Multitouch ===
    0x06, 0x00, 0xFF, 0x09, 0x0C, 0xA1, 0x01, 0x06, 0x00, 0xFF,
    0x09, 0x0C, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x85, 0x44, 0x75,
    0x08, 0x96, 0x6B, 0x05, 0x81, 0x00, 0xC0,
};

static const uint8_t actuator_report_desc[] = {
    0x06, 0x00, 0xFF, 0x09, 0x0D, 0xA1, 0x01, 0x06, 0x00, 0xFF,
    0x09, 0x0D, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x85,
    0x3F, 0x96, 0x0F, 0x00, 0x81, 0x02, 0x09, 0x0D, 0x85, 0x53,
    0x96, 0x3F, 0x00, 0x91, 0x02, 0xC0,
};

#define TUSB_DESC_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN + TUD_HID_INOUT_DESC_LEN)
static const uint8_t mt2_config_desc[] = {
    TUD_CONFIG_DESCRIPTOR(1, 2, 0, TUSB_DESC_TOTAL_LEN, 0, 500),
    TUD_HID_DESCRIPTOR(0, 4, HID_ITF_PROTOCOL_NONE, sizeof(trackpad_report_desc), 0x81, 64, 1),
    TUD_HID_INOUT_DESCRIPTOR(1, 5, HID_ITF_PROTOCOL_NONE, sizeof(actuator_report_desc), 0x02, 0x82, 64, 1),
};

/* ---------------- Apple 私有 Feature 数据（真实 MT2 抓包） ---------------- */
// Feature 0xDB: compound device properties (Interface 1), 75 bytes data
static const uint8_t feature_db_if1[] = {
    0x01, 0x02, 0x00, 0xd1, 0x81, 0x0f, 0x00, 0xd3, 0x01, 0x16, 0x1e, 0x05, 0x15, 0x00, 0x14, 0x1e,
    0x62, 0x05, 0x00, 0x00, 0x01, 0x00, 0x10, 0x00, 0xd0, 0x02, 0x01, 0x00, 0x14, 0x01, 0x00, 0x1e,
    0x00, 0x02, 0x14, 0x02, 0x01, 0x0e, 0x02, 0x00, 0x07, 0x00, 0xa1, 0x00, 0x00, 0x05, 0x00, 0xfa,
    0x01, 0x11, 0x00, 0xd9, 0xf0, 0x3c, 0x00, 0x00, 0x20, 0x2b, 0x00, 0x00, 0x44, 0xe3, 0x52,
    0xff, 0xbd, 0x1e, 0xe4, 0x26,
    0x05, 0x00, 0x7f, 0x00, 0x00, 0x00, 0x00,
};

static uint8_t s_feature_01[4] = {0x99, 0x00, 0x02, 0x00};
static uint8_t s_feature_99[2] = {0x00, 0x00};
static uint8_t s_actuator_feat[4][16];
static uint8_t s_actuator_feat_len[4];

static volatile bool s_mt_enabled;
static volatile TickType_t s_mt_enabled_at;
static volatile TickType_t s_last_tx;
/* 2026-12-15: 免按键更新通道。主机通过 Feature 0xE1 下发 1=重启进 ROM 下载模式 2=普通重启,
 * 固件在主任务里延迟 150ms(等 Feature 传输收尾)后执行,这样 Mac 端发一条命令就能自动烧录。 */
static volatile int s_reboot_req;
/* 2026-12-16: 主机直接触发某个手势(Feature 0xE1 mode=3, 第二字节=1..6)，用于受控单步测试，
 * 不依赖 BOOT 按键计数，方便主机端把每个动作与 macOS 响应精确对应起来。 */
static volatile int s_req_action;
/* 2026-12-16 V0.3b: 分段慢速三指横滑（慢速拖拽切换空间/全屏页面）。
 * 主机命令 Feature 0xE1 mode=4: buffer[1]=目标百分比, buffer[2]=方向(0=沿用/自动交替 1=右 2=左)
 *   pct 1..100 -> 平滑推进到该百分比并保持三指接触(不抬起)
 *   pct 0      -> 取消(原地抬手)
 *   pct 101    -> 释放完成(抬手)
 * s_slow_req: 1..100 步进, 101 释放, 102 取消, 0=无请求 */
static volatile int s_slow_req;
static volatile int s_slow_dir_req;
/* 2026-12-16: BOOT 分段慢速手势的轴模式：0=横向三指切空间(默认)，1=纵向三指上滑(调度中心)。
 * 主机命令 Feature 0xE1 mode=5 切换；纵向一轮完成后自动回到 0。 */
static volatile int s_slow_mode;

/* ---------------- TinyUSB HID 回调 ---------------- */
uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    if (instance == 0) return trackpad_report_desc;
    return actuator_report_desc;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t reqlen)
{
    if (instance == 0) {
        if (report_type == HID_REPORT_TYPE_FEATURE) {
            switch (report_id) {
            case 0x00: buffer[0] = 0x01; dbg("GET F00 reqlen=%u", reqlen); return 1;
            case 0x01: {
                uint16_t n = reqlen < sizeof(s_feature_01) ? reqlen : sizeof(s_feature_01);
                memcpy(buffer, s_feature_01, n);
                dbg("GET F01 -> %02X %02X %02X %02X", s_feature_01[0], s_feature_01[1], s_feature_01[2], s_feature_01[3]);
                return n;
            }
            case 0x02: buffer[0] = s_mt_enabled ? 0x01 : 0x00; dbg("GET F02 -> %d", s_mt_enabled); return 1;
            case 0xDB: {
                uint16_t n = reqlen < sizeof(feature_db_if1) ? reqlen : sizeof(feature_db_if1);
                memcpy(buffer, feature_db_if1, n);
                dbg("GET FDB n=%u", n);
                return n;
            }
            case 0x99: {
                uint16_t n = reqlen < sizeof(s_feature_99) ? reqlen : sizeof(s_feature_99);
                memcpy(buffer, s_feature_99, n);
                dbg("GET F99");
                return n;
            }
            case 0xEE: { // 调试日志读取
                uint16_t n = reqlen < 60 ? reqlen : 60;
                portENTER_CRITICAL(&s_log_mux);
                for (int i = 0; i < n; i++) {
                    int p = s_log_off + i;
                    buffer[i] = (p < s_log_len && p < LOG_CAP) ? s_log[p] : 0;
                }
                portEXIT_CRITICAL(&s_log_mux);
                return n;
            }
            default:
                dbg("GET Frem? %02X type=%d", report_id, report_type);
                return 0;
            }
        }
        return 0;
    }
    // instance 1: actuator
    if (report_type == HID_REPORT_TYPE_FEATURE) {
        // 2026-12-15: 接口0被 Apple 驱动独占无法打开，日志改从接口1(未声明ID亦可透传)读回
        if (report_id == 0xEE) {
            uint16_t n = reqlen < 60 ? reqlen : 60;
            portENTER_CRITICAL(&s_log_mux);
            for (int i = 0; i < n; i++) {
                int p = s_log_off + i;
                buffer[i] = (p < s_log_len && p < LOG_CAP) ? s_log[p] : 0;
            }
            portEXIT_CRITICAL(&s_log_mux);
            return n;
        }
        if (report_id >= 0x21 && report_id <= 0x24) {
            int idx = report_id - 0x21;
            uint16_t n = s_actuator_feat_len[idx];
            if (n > reqlen) n = reqlen;
            memcpy(buffer, s_actuator_feat[idx], n);
            dbg("ACT GET F%02X n=%u", report_id, n);
            return n;
        }
        dbg("ACT GET Frem? %02X", report_id);
    }
    return 0;
}

/* 主机命令(Feature 0xE1)统一处理：TinyUSB 已把与 report_id 相同的首字节剥掉，
 * buffer[0] 是 mode。mode 3=手势(N), mode 4=慢速三指分段(百分比,方向), mode 5=慢速轴模式, 其他=重启/下载。 */
static void handle_host_cmd(uint8_t const *buffer, uint16_t bufsize)
{
    uint8_t mode = (bufsize >= 1) ? buffer[0] : 0;
    if (mode == 3) {
        s_req_action = (bufsize >= 2) ? buffer[1] : 1;
        dbg("REQ gesture %d", s_req_action);
    } else if (mode == 4) {
        int pct = (bufsize >= 2) ? buffer[1] : 0;
        int dir = (bufsize >= 3) ? buffer[2] : 0;
        s_slow_dir_req = dir;
        s_slow_req = (pct == 0) ? 102 : (pct > 101 ? 101 : pct);
        dbg("REQ slow pct=%d dir=%d", pct, dir);
    } else if (mode == 5) {
        int m = (bufsize >= 2) ? buffer[1] : 0;
        s_slow_mode = (m == 1) ? 1 : 0;
        dbg("REQ slowmode=%d (%s)", s_slow_mode, s_slow_mode ? "up" : "side");
    } else {
        s_reboot_req = mode;
        dbg("REQ reboot mode=%d", s_reboot_req);
    }
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize)
{
    if (instance == 0) {
        if (report_type == HID_REPORT_TYPE_FEATURE) {
            switch (report_id) {
            case 0x01: {
                /* 2026-12-16 修正: macOS 的 SET Feature(0x01) 是"子报告选择器":
                 *   USB 线上负载 = [0x01, sub]，TinyUSB 在负载首字节 == report_id 时
                 *   会把首字节剥掉, 所以回调实际拿到的是 1 字节 [sub]；
                 *   有的主机/系统也会发成 [0x01, sub] 两字节。两种都认。
                 * 旧代码只认两字节形态, 于是 1 字节 [DB] 走了 raw 分支, s_feature_01
                 * 变成 {DB,00,02,00}: 0xDB 属性块被报成 2 字节(实际 75 字节),
                 * D1/D3/D0/A1/D9/7F 也全被报成 2 字节且 GET 全部 STALL,
                 * 驱动读不到任何设备属性, 之后 F99/Actuator 配置全部没发生。 */
                uint8_t sub;
                bool is_sel;
                if (bufsize == 1) {
                    sub = buffer[0];
                    is_sel = true;
                } else if (bufsize >= 2 && buffer[0] == 0x01) {
                    sub = buffer[1];
                    is_sel = true;
                } else {
                    sub = 0;
                    is_sel = false;
                }
                if (is_sel) {
                    uint16_t data_len = 0;
                    if (sub == 0xDB) data_len = sizeof(feature_db_if1);
                    else if (sub == 0x99) data_len = sizeof(s_feature_99);
                    s_feature_01[0] = sub;
                    s_feature_01[1] = 0x00;
                    s_feature_01[2] = (uint8_t)(data_len & 0xFF);
                    s_feature_01[3] = (uint8_t)(data_len >> 8);
                    dbg("SET F01 sel sub=%02X len=%u", sub, data_len);
                } else {
                    uint16_t n = bufsize < sizeof(s_feature_01) ? bufsize : sizeof(s_feature_01);
                    memcpy(s_feature_01, buffer, n);
                    dbg("SET F01 raw n=%u", bufsize);
                }
                break;
            }
            case 0x02: {
                bool en = (bufsize >= 1 && buffer[0] != 0);
                if (en != s_mt_enabled) {
                    s_mt_enabled = en;
                    if (en) s_mt_enabled_at = xTaskGetTickCount();
                }
                dbg("SET F02 -> MT %d", en);
                break;
            }
            case 0x99: {
                uint16_t n = bufsize < sizeof(s_feature_99) ? bufsize : sizeof(s_feature_99);
                memcpy(s_feature_99, buffer, n);
                dbg("SET F99 n=%u %02X %02X", bufsize, buffer[0], bufsize > 1 ? buffer[1] : 0);
                break;
            }
            case 0xEF: {
                int off = (bufsize >= 2) ? (buffer[0] | (buffer[1] << 8)) : (bufsize ? buffer[0] : 0);
                s_log_off = off;
                break;
            }
            case 0xE1: // 主机命令: 1=下载模式 2=普通重启 3=触发手势 4=慢速三指分段
                handle_host_cmd(buffer, bufsize);
                break;
            default:
                dbg("SET Frem %02X n=%u", report_id, bufsize);
                break;
            }
        } else if (report_type == HID_REPORT_TYPE_OUTPUT) {
            dbg("TP OUT rid=%02X n=%u", report_id, bufsize);
        }
        return;
    }
    // instance 1: actuator
    if (report_type == HID_REPORT_TYPE_FEATURE && report_id == 0xEF) {
        s_log_off = (bufsize >= 2) ? (buffer[0] | (buffer[1] << 8)) : (bufsize ? buffer[0] : 0);
        return;
    }
    if (report_type == HID_REPORT_TYPE_FEATURE && report_id == 0xE1) { // 主机命令
        handle_host_cmd(buffer, bufsize);
        return;
    }
    if (report_type == HID_REPORT_TYPE_FEATURE && report_id >= 0x21 && report_id <= 0x24) {
        int idx = report_id - 0x21;
        uint16_t n = bufsize < 16 ? bufsize : 16;
        memcpy(s_actuator_feat[idx], buffer, n);
        s_actuator_feat_len[idx] = (uint8_t)n;
        dbg("ACT SET F%02X n=%u", report_id, bufsize);
    } else if (report_type == HID_REPORT_TYPE_OUTPUT) {
        dbg("ACT OUT rid=%02X n=%u", bufsize ? buffer[0] : 0, bufsize);
    } else {
        dbg("ACT SET t=%d rid=%02X n=%u", report_type, report_id, bufsize);
    }
}

/* ---------------- 真实 MT2 触摸报告模板（30 字节含报告 ID 0x02） ---------------- */
static const uint8_t TPL_NONE[30] = {
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x31, 0x5c, 0x29, 0x88, 0x9b, 0x5b, 0xb6, 0x23,
    0x53, 0x7e, 0x18, 0x0d, 0x25, 0xbe, 0xff, 0xc7, 0x23, 0x6c, 0x87, 0x12, 0x0d, 0x28,
};
static const uint8_t TPL_APPROACH[30] = {
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x31, 0xb4, 0x29, 0x88, 0xa5, 0x5b, 0xbb, 0x6b,
    0x5a, 0x83, 0x1a, 0x10, 0x85, 0xc2, 0x3f, 0xcf, 0x6f, 0x6e, 0x87, 0x15, 0x0e, 0x88,
};
static const uint8_t TPL_TOUCH[30] = {
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x31, 0x0c, 0x2a, 0x88, 0xaf, 0xdb, 0xc0, 0x8b,
    0x62, 0x89, 0x1b, 0x15, 0x85, 0xda, 0xff, 0xc0, 0x8b, 0x62, 0x89, 0x1b, 0x15, 0x08,
};
static const uint8_t TPL_RELEASE[30] = {
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x31, 0x00, 0x00, 0x88,
    0xaf, 0xdb, 0x00, 0xc0, 0x40, 0x50, 0x10, 0x03, 0x85,
    0xda, 0xff, 0x00, 0xc0, 0x40, 0x50, 0x10, 0x03, 0x08,
};
static const uint8_t TPL_GONE[30] = {
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x31, 0x00, 0x00, 0x88,
    0xaf, 0xdb, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x85,
    0xda, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08,
};

static uint16_t s_ts = 10000;

/* 触摸点属性字节(取自真机模板对应状态) */
static const uint8_t ATTR_TOUCH[4] = {0x62, 0x89, 0x1B, 0x15};
static const uint8_t ATTR_APPROACH[4] = {0x5A, 0x83, 0x1A, 0x10};
static const uint8_t ATTR_RELEASE[4] = {0x40, 0x50, 0x10, 0x03};
static const uint8_t ATTR_NONE[4] = {0x00, 0x00, 0x00, 0x00};

static void put_touch_attr(uint8_t *t, uint8_t id, int16_t x, int16_t y, uint8_t state, const uint8_t attrs[4])
{
    uint16_t xr = (uint16_t)x & 0x1FFF;
    uint16_t yr = (uint16_t)(-(int32_t)y) & 0x1FFF;
    t[0] = (uint8_t)(xr & 0xFF);
    t[1] = (uint8_t)(((xr >> 8) & 0x1F) | ((yr & 0x07) << 5));
    t[2] = (uint8_t)((yr >> 3) & 0xFF);
    t[3] = (uint8_t)((state & 0xC0) | ((yr >> 11) & 0x03));
    t[4] = attrs[0];
    t[5] = attrs[1];
    t[6] = attrs[2];
    t[7] = attrs[3];
    t[8] = (uint8_t)((id & 0x0F) | 0x80); // orientation = 0
}

static void put_touch(uint8_t *t, uint8_t id, int16_t x, int16_t y, uint8_t state)
{
    put_touch_attr(t, id, x, y, state, ATTR_TOUCH);
}

/* 单指报告(21 字节 = 12 头 + 1×9 槽)。state=0x00 时头 byte7 置 0 表示手指已离开。 */
static int build_report1(uint8_t *out, uint8_t id, int16_t x, int16_t y, uint8_t state, const uint8_t attrs[4])
{
    memset(out, 0, 21);
    out[0] = 0x02;
    out[7] = (state != 0x00) ? 0x01 : 0x00;
    out[8] = 0x31;
    out[9] = (uint8_t)(s_ts & 0xFF);
    out[10] = (uint8_t)(s_ts >> 8);
    out[11] = 0x88;
    s_ts = (uint16_t)(s_ts + 32);
    put_touch_attr(out + 12, id, x, y, state, attrs);
    return 21;
}

static bool send_wire(const uint8_t *wire, int len)
{
    for (int k = 0; k < 50; k++) {
        if (tud_hid_n_ready(0)) break;
        vTaskDelay(1);
    }
    bool ok = tud_hid_n_report(0, 0, wire, (uint16_t)len);
    if (!ok) dbg("TX busy len=%d", len);
    else s_last_tx = xTaskGetTickCount();
    return ok;
}

static void delay_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

/* 2026-12-15 修正: 模板帧(NONE/APPROACH/GONE)也必须写单调时间戳。
 * 之前模板直接发抓包里的固定值，GONE 更是 0x0000，时间戳倒退后 macOS 驱动
 * 会把后续手势全部忽略(实测: 第1次 BOOT 有效，之后 3 次全部无反应)。 */
static void send_tpl(const uint8_t *tpl)
{
    uint8_t r[30];
    memcpy(r, tpl, 30);
    r[9] = (uint8_t)(s_ts & 0xFF);
    r[10] = (uint8_t)(s_ts >> 8);
    s_ts = (uint16_t)(s_ts + 32);
    send_wire(r, 30);
}

/* 单指滑动：from_x → to_x，y 固定。gap_ms = 每帧间隔。
 * 全程 21 字节纯单指报告，状态依次 APPROACH(0x40) → CONTACT(0x80)×N → RELEASE(0xC0) → 离开。
 * 2026-12-16 修正: 不再用 30 字节双指 NONE/APPROACH 模板开头 —— 驱动会先进入双指
 * 手势状态, 之后即便只剩一根手指也不会再移动光标(真机 macOS 同样如此)；且每帧的
 * 手指数必须与报告长度(12+9N)一致。 */
static void run_swipe1_ex(const char *name, int16_t from_x, int16_t to_x, int gap_ms, int hdr_dx)
{
    dbg("GESTURE %s mt=%d x:%d->%d gap=%d hdr_dx=%d", name, s_mt_enabled, from_x, to_x, gap_ms, hdr_dx);
    const int steps = 100;
    int16_t x = from_x, y = 0;
    const uint8_t id = 5;
    uint8_t rep[21];

    build_report1(rep, id, x, y, 0x40, ATTR_APPROACH);
    send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
    build_report1(rep, id, x, y, 0x80, ATTR_TOUCH);
    send_wire(rep, sizeof(rep)); delay_ms(gap_ms);

    for (int i = 0; i < steps; i++) {
        build_report1(rep, id, x, y, 0x80, ATTR_TOUCH);
        if (hdr_dx) rep[2] = (uint8_t)(int8_t)hdr_dx;
        send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
        x = (int16_t)(x + (to_x - from_x) / steps);
    }
    for (int i = 0; i < 8; i++) { // hold: establish zero velocity
        build_report1(rep, id, x, y, 0x80, ATTR_TOUCH);
        if (hdr_dx) rep[2] = (uint8_t)(int8_t)hdr_dx;
        send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
    }
    for (int i = 0; i < 2; i++) {
        build_report1(rep, id, x, y, 0xC0, ATTR_RELEASE);
        send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
    }
    build_report1(rep, id, x, y, 0x00, ATTR_NONE);
    send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
    dbg("GESTURE %s done", name);
}

static void run_swipe1(const char *name, int16_t from_x, int16_t to_x)
{
    run_swipe1_ex(name, from_x, to_x, 10, 0);
}

/* 实验 D2: 单指触摸期间把报告头 byte[1] 的按键位(click)置 1, 看按下状态是否让驱动走指针/拖拽路径 */
static void run_swipe1_drag(const char *name, int16_t from_x, int16_t to_x, int gap_ms)
{
    dbg("GESTURE %s drag mt=%d x:%d->%d gap=%d", name, s_mt_enabled, from_x, to_x, gap_ms);
    const int steps = 100;
    int16_t x = from_x, y = 0;
    const uint8_t id = 5;
    uint8_t rep[21];
    build_report1(rep, id, x, y, 0x40, ATTR_APPROACH); rep[1] = 1;
    send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
    build_report1(rep, id, x, y, 0x80, ATTR_TOUCH); rep[1] = 1;
    send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
    for (int i = 0; i < steps; i++) {
        build_report1(rep, id, x, y, 0x80, ATTR_TOUCH); rep[1] = 1;
        send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
        x = (int16_t)(x + (to_x - from_x) / steps);
    }
    for (int i = 0; i < 8; i++) {
        build_report1(rep, id, x, y, 0x80, ATTR_TOUCH); rep[1] = 1;
        send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
    }
    for (int i = 0; i < 2; i++) {
        build_report1(rep, id, x, y, 0xC0, ATTR_RELEASE); rep[1] = 1;
        send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
    }
    build_report1(rep, id, x, y, 0x00, ATTR_NONE);
    send_wire(rep, sizeof(rep)); delay_ms(gap_ms);
    dbg("GESTURE %s done", name);
}

/* 实验 D3: 触摸帧(21B) 与 8 字节 Mouse collection 相对位移帧交替发送 */
static void run_interleave(const char *name, int16_t from_x, int16_t to_x, int8_t dx, int pairs)
{
    dbg("GESTURE %s interleave mt=%d x:%d->%d dx=%d pairs=%d", name, s_mt_enabled, from_x, to_x, dx, pairs);
    int16_t x = from_x, y = 0;
    const uint8_t id = 5;
    uint8_t rep[21];
    build_report1(rep, id, x, y, 0x40, ATTR_APPROACH);
    send_wire(rep, sizeof(rep)); delay_ms(4);
    for (int i = 0; i < pairs; i++) {
        build_report1(rep, id, x, y, 0x80, ATTR_TOUCH);
        send_wire(rep, sizeof(rep)); delay_ms(4);
        uint8_t m[8] = {0x02, 0x00, (uint8_t)dx, 0x00, 0x00, 0x00, 0x00, 0x00};
        send_wire(m, sizeof(m)); delay_ms(4);
        x = (int16_t)(x + (to_x - from_x) / pairs);
    }
    build_report1(rep, id, x, y, 0xC0, ATTR_RELEASE);
    send_wire(rep, sizeof(rep)); delay_ms(4);
    build_report1(rep, id, x, y, 0x00, ATTR_NONE);
    send_wire(rep, sizeof(rep)); delay_ms(4);
    dbg("GESTURE %s done", name);
}

/* 实验 E: 用 8 字节 Mouse collection 报告做一次左键单击(byte[1] bit0=1 按下 -> 0 抬起) */
static void run_click(const char *name)
{
    dbg("GESTURE %s click mt=%d", name, s_mt_enabled);
    for (int i = 0; i < 3; i++) {
        uint8_t r[8] = {0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        send_wire(r, sizeof(r));
        delay_ms(8);
    }
    for (int i = 0; i < 3; i++) {
        uint8_t r[8] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        send_wire(r, sizeof(r));
        delay_ms(8);
    }
    dbg("GESTURE %s done", name);
}

/* 实验 C: 纯 Mouse collection 报告(8 字节 = ID 0x02 + 7 字节鼠标报告:
 * byte1=buttons, byte2=relX, byte3=relY, byte4..7 padding)，不发触摸槽。
 * 描述符里 Report ID 0x02 的 Mouse collection 正是这个布局。 */
static void run_hdrmouse8(const char *name, int8_t dx, int8_t dy, int frames, int gap_ms)
{
    dbg("GESTURE %s hdrmouse8 dx=%d dy=%d frames=%d gap=%d mt=%d", name, dx, dy, frames, gap_ms, s_mt_enabled);
    for (int i = 0; i < frames; i++) {
        uint8_t r[8] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        r[2] = (uint8_t)dx;
        r[3] = (uint8_t)dy;
        send_wire(r, sizeof(r));
        delay_ms(gap_ms);
    }
    dbg("GESTURE %s done", name);
}

/* 实验 A1: 只在报告头 byte[2..3] 写相对位移(标准鼠标字段)，不发送任何手指数据。
 * bt2usb 笔记提到早期版本就是靠这两个字节让 macOS 光标移动的，验证当前系统是否仍吃。 */
static void run_hdrmouse(const char *name, int8_t dx, int8_t dy, int frames, int gap_ms)
{
    dbg("GESTURE %s hdrmouse dx=%d dy=%d frames=%d gap=%d mt=%d", name, dx, dy, frames, gap_ms, s_mt_enabled);
    for (int i = 0; i < frames; i++) {
        uint8_t r[30];
        memcpy(r, TPL_GONE, 30);
        r[1] = 0;
        r[2] = (uint8_t)dx;
        r[3] = (uint8_t)dy;
        r[9] = (uint8_t)(s_ts & 0xFF);
        r[10] = (uint8_t)(s_ts >> 8);
        s_ts = (uint16_t)(s_ts + 32);
        send_wire(r, 30);
        delay_ms(gap_ms);
    }
    dbg("GESTURE %s done", name);
}

/* 双指上下滚动：直接复用真实 MT2 模板，只改时间戳与 Y */
static void patch_tpl_y(uint8_t *r, int16_t y)
{
    r[9] = (uint8_t)(s_ts & 0xFF);
    r[10] = (uint8_t)(s_ts >> 8);
    s_ts = (uint16_t)(s_ts + 32);
    for (int f = 0; f < 2; f++) {
        uint8_t *t = r + 12 + 9 * f;
        int32_t ny = (-(int32_t)y) & 0x1FFF;
        t[1] = (uint8_t)((t[1] & 0x1F) | ((ny & 0x07) << 5));
        t[2] = (uint8_t)((ny >> 3) & 0xFF);
        t[3] = (uint8_t)((t[3] & 0xFC) | ((ny >> 11) & 0x03));
    }
}

/* bt2usb 工程里 TEMPLATE_TOUCH 的第 2 指属性字节(与我们抓包的模板略有不同) */
static const uint8_t TPL_TOUCH_BT2[30] = {
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x31, 0x0c, 0x2a, 0x88, 0xaf, 0xdb, 0xc0, 0x8b,
    0x62, 0x89, 0x1b, 0x15, 0x85, 0xda, 0xff, 0xd6, 0x8f, 0x75, 0x80, 0x16, 0x12, 0x08,
};

static void run_scroll2_ex(const char *name, int16_t dy_total, int gap_ms, bool bt2_tpl)
{
    dbg("GESTURE %s scroll2 dy=%d gap=%d bt2tpl=%d mt=%d", name, dy_total, gap_ms, bt2_tpl, s_mt_enabled);
    const uint8_t *tpl_touch = bt2_tpl ? TPL_TOUCH_BT2 : TPL_TOUCH;
    uint8_t r[30];
    send_tpl(TPL_NONE); delay_ms(gap_ms);
    memcpy(r, TPL_APPROACH, 30); patch_tpl_y(r, 0); send_wire(r, 30); delay_ms(gap_ms);

    const int steps = 50;
    int16_t y = 0;
    for (int i = 0; i < steps; i++) {
        y = (int16_t)(y + dy_total / steps);
        memcpy(r, tpl_touch, 30);
        patch_tpl_y(r, y);
        send_wire(r, 30); delay_ms(gap_ms);
    }
    for (int i = 0; i < 8; i++) {
        memcpy(r, tpl_touch, 30);
        patch_tpl_y(r, y);
        send_wire(r, 30); delay_ms(gap_ms);
    }
    for (int i = 0; i < 2; i++) {
        memcpy(r, TPL_RELEASE, 30);
        patch_tpl_y(r, y);
        send_wire(r, 30); delay_ms(gap_ms);
    }
    send_tpl(TPL_GONE); delay_ms(gap_ms);
    dbg("GESTURE %s done", name);
}

static void run_scroll2(int16_t dy_total)
{
    run_scroll2_ex("scroll2", dy_total, 8, false);
}

/* ================= V0.3 手势轨迹（捏合 / 三指四指轻扫） =================
 * 触点记录按 ELAN-Magic-Trackpad 的 MT2 编码器（在 macOS 上实测可用）构造：
 *  报告 = 12 字节头 + 9*N 字节触点，报告 ID 0x02（与旧模板同一套头）
 *  头: 02 btn 00 00 00 00 00 touching 31 ts_lo ts_hi 88（touching=1 有触点 / 0 无）
 *  触点 9B: 前 4 字节为 u32 LE = X[0:13] | Y[13:26] | finger_type[26:29] | state[29:32]
 *    X: -3678(左缘)..+3934(右缘)   Y: +2478(上缘)..-2587(下缘)（13 位有符号）
 *    finger_type: 0 未定义 1 拇指 2 食指 3 中指 4 无名指 5 小指 6 手掌
 *    state: 3 开始(START) 4 持续(ACTIVE) 7 抬起(STOP)（Linux 驱动按 &0xC0 看: 0x40 起/0x80 触/0xC0 离）
 *    t4 major=0x66 t5 minor=0x58 t6 size=0x17 t7 pressure=0x25（ELAN 实测 FINGER 形状）
 *    t8 = id | 0x80（orientation 0）
 *  抬手收尾（ELAN encoder lift_reports）：
 *    STOP 帧 → 10ms 后同帧 → 清掉首触点 type/state 的帧 → 10ms 后纯 12 字节头 → 再 ~250ms 空头尾帧
 *    （空头尾帧供 macOS 的轻点/拖移识别器计时）
 */
#define GF_START 3
#define GF_ACTIVE 4
#define GF_STOP 7

typedef struct {
    int16_t x, y;
    uint8_t type, state, id;
} gfinger_t;

static void gf_put(uint8_t *t, const gfinger_t *f)
{
    uint32_t v = ((uint32_t)f->x & 0x1FFF)
               | (((uint32_t)f->y & 0x1FFF) << 13)
               | (((uint32_t)(f->type & 0x7)) << 26)
               | (((uint32_t)(f->state & 0x7)) << 29);
    t[0] = (uint8_t)(v & 0xFF);
    t[1] = (uint8_t)((v >> 8) & 0xFF);
    t[2] = (uint8_t)((v >> 16) & 0xFF);
    t[3] = (uint8_t)((v >> 24) & 0xFF);
    t[4] = 0x66; t[5] = 0x58; t[6] = 0x17; t[7] = 0x25;
    t[8] = (uint8_t)((f->id & 0x0F) | 0x80);
}

/* 发一帧 n 指报告；gap_ms>0 时按 gap_ms 等待；ts_inc = 下一帧时间戳增量（ms<<3）。
 * 保持帧（手指不动）按真实经过时间推进时间戳，帧间位移帧按 gap_ms 推进。 */
static void gf_send_ts(const gfinger_t *f, int n, int gap_ms, uint8_t button, int ts_inc)
{
    uint8_t rep[64];
    int len = 12 + 9 * n;
    memset(rep, 0, (size_t)len);
    rep[0] = 0x02;
    rep[1] = button;
    rep[7] = (n > 0) ? 0x01 : 0x00;
    rep[8] = 0x31;
    rep[9] = (uint8_t)(s_ts & 0xFF);
    rep[10] = (uint8_t)(s_ts >> 8);
    rep[11] = 0x88;
    s_ts = (uint16_t)(s_ts + ts_inc);
    for (int i = 0; i < n; i++) gf_put(rep + 12 + 9 * i, &f[i]);
    send_wire(rep, len);
    if (gap_ms > 0) delay_ms(gap_ms);
}

static void gf_send(const gfinger_t *f, int n, int gap_ms, uint8_t button)
{
    gf_send_ts(f, n, gap_ms, button, gap_ms > 0 ? gap_ms * 8 : 32);
}

/* 抬手：STOP 帧 → 10ms 重复 → 清首触点 type/state → 10ms 后纯头 → 30 帧空头尾帧（~240ms） */
static void gf_lift(gfinger_t *f, int n, uint8_t button)
{
    for (int i = 0; i < n; i++) f[i].state = GF_STOP;
    gf_send(f, n, 0, button);
    delay_ms(10);
    gf_send(f, n, 0, button);
    uint8_t t0 = f[0].type, s0 = f[0].state;
    f[0].type = 0; f[0].state = 0;
    gf_send(f, n, 0, button);
    f[0].type = t0; f[0].state = s0;
    delay_ms(10);
    gf_send(f, 0, 0, 0);
    for (int i = 0; i < 30; i++) {
        gf_send(f, 0, 0, 0);
        delay_ms(8);
    }
}

/* 双指捏合/张开：两指(食指 2 + 中指 3)位于 y=0，间距 d0 → d1 */
static void gesture_pinch(const char *name, int16_t d0, int16_t d1, int steps, int gap_ms)
{
    dbg("GESTURE %s pinch d:%d->%d steps=%d gap=%d mt=%d", name, d0, d1, steps, gap_ms, s_mt_enabled);
    gfinger_t f[2] = {
        {0, 0, 2, GF_START, 5},
        {0, 0, 3, GF_START, 6},
    };
    f[0].x = (int16_t)(-d0 / 2);
    f[1].x = (int16_t)(d0 / 2);
    gf_send(f, 2, gap_ms, 0);
    f[0].state = GF_ACTIVE;
    f[1].state = GF_ACTIVE;
    for (int i = 1; i <= steps; i++) {
        int16_t d = (int16_t)(d0 + (int32_t)(d1 - d0) * i / steps);
        f[0].x = (int16_t)(-d / 2);
        f[1].x = (int16_t)(d / 2);
        gf_send(f, 2, gap_ms, 0);
    }
    for (int i = 0; i < 6; i++) gf_send(f, 2, gap_ms, 0);
    gf_lift(f, 2, 0);
    dbg("GESTURE %s done", name);
}

/* N 指平移：vertical=0 横向(三指/四指左右滑), vertical=1 纵向(上下滑=调度中心)。
 * 手指基准间距 1200；pos 从 from 移到 to；back=1 时到 to 后原路退回 from(半途折返)。 */
static void gesture_slide_n(const char *name, int n, int vertical, int16_t from, int16_t to,
                            int steps, int gap_ms, int back)
{
    dbg("GESTURE %s slide n=%d v=%d %d->%d steps=%d gap=%d back=%d mt=%d",
        name, n, vertical, from, to, steps, gap_ms, back, s_mt_enabled);
    gfinger_t f[4];
    int16_t base[4];
    for (int i = 0; i < n; i++) {
        base[i] = (int16_t)((i - (n - 1) / 2) * 1200);
        f[i].x = base[i];
        f[i].y = vertical ? from : -200;
        if (!vertical) f[i].x = (int16_t)(base[i] + from);
        f[i].type = (uint8_t)(2 + i);
        f[i].state = GF_START;
        f[i].id = (uint8_t)(5 + i);
    }
    gf_send(f, n, gap_ms, 0);
    for (int i = 0; i < n; i++) f[i].state = GF_ACTIVE;
    for (int pass = 0; pass < (back ? 2 : 1); pass++) {
        int16_t a = (pass == 0) ? from : to;
        int16_t b = (pass == 0) ? to : from;
        for (int i = 1; i <= steps; i++) {
            int16_t pos = (int16_t)(a + (int32_t)(b - a) * i / steps);
            for (int k = 0; k < n; k++) {
                if (vertical) f[k].y = pos;
                else f[k].x = (int16_t)(base[k] + pos);
            }
            gf_send(f, n, gap_ms, 0);
        }
    }
    int16_t end = back ? from : to;
    for (int k = 0; k < n; k++) {
        if (vertical) f[k].y = end;
        else f[k].x = (int16_t)(base[k] + end);
    }
    for (int i = 0; i < 6; i++) gf_send(f, n, gap_ms, 0);
    gf_lift(f, n, 0);
    dbg("GESTURE %s done", name);
}

/* ================= V0.3b 分段慢速三指横滑 =================
 * 目的：模拟"三指按住慢慢拖空间切换"的跟手过程，观察系统在哪个进度卡顿。
 * 与 gesture_slide_n 的区别：每次只把三指从当前位置平滑推到目标进度(百分比)，然后保持
 * 三指接触不抬起（probe_task 每 ~10ms 补一帧静止保持帧，时间戳按真实经过时间递增），
 * 等下一次 BOOT/主机命令再继续；到 100% 或收到 release 才抬手。
 * 进度 p 的位置：x = from + (to-from)*p/100；向右滑 from=-1200→to=+1600，
 * 向左滑 from=+1600→to=-1200（与 V0.3 已实测有效的满程三指手势同一行程）。
 */
#define SLOW_N 3
#define SLOW_Y (-200)
#define SLOW_X_R0 (-1200)
#define SLOW_X_R1 (1600)
#define SLOW_Y0 (-1600)   // 纵向起点(靠下)
#define SLOW_Y1 (1300)    // 纵向终点(靠上)
#define SLOW_BASE_GAP 1200
#define SLOW_IDLE_TIMEOUT_MS 20000
#define SLOW_UNITS_PER_STEP 8

static const uint8_t SLOW_BOOT_STEPS[] = {10, 15, 25, 35, 40, 45, 50, 55, 60, 70, 80, 90, 100};

typedef struct {
    bool active;              // 三指正在接触保持中
    int axis;                 // 0=横向(切空间) 1=纵向(调度中心)
    int dir;                  // 横向: +1=手指从左向右(R) -1=从右向左(L)；纵向: +1=从下向上(U) -1=从上向下(D)
    int pct;                  // 当前进度 0..100
    int16_t pos;              // 当前三指整体偏移（横向为 x，纵向为 y）
    gfinger_t f[SLOW_N];
    TickType_t last_cmd_tick;   // 最近一次推进时间（空闲超时用）
    TickType_t last_frame_tick; // 最近一帧发送时间（保持帧时间戳用）
} slow_swipe_t;

static slow_swipe_t s_slow;
/* 下一段横向手势方向：默认 -1 = 手指从右向左滑（pos 1600→-1200），屏幕内容左移，露出右侧
 * 的下一个空间（主桌面 → 右侧全屏页面/下一个桌面）；一段完成后自动交替为 +1 返回。 */
static int s_slow_next_dir = -1;
static int s_slow_boot_idx;      // BOOT 分段索引

static const char *slow_dir_label(int axis, int dir)
{
    if (axis == 1) return dir > 0 ? "U" : "D";
    return dir > 0 ? "R" : "L";
}

static int16_t slow_pos_of_pct(int axis, int dir, int pct)
{
    int from, to;
    if (axis == 1) {
        from = (dir > 0) ? SLOW_Y0 : SLOW_Y1;
        to = (dir > 0) ? SLOW_Y1 : SLOW_Y0;
    } else {
        from = (dir > 0) ? SLOW_X_R0 : SLOW_X_R1;
        to = (dir > 0) ? SLOW_X_R1 : SLOW_X_R0;
    }
    return (int16_t)(from + (to - from) * pct / 100);
}

static void slow_apply_pos(int16_t pos)
{
    for (int i = 0; i < SLOW_N; i++) {
        if (s_slow.axis == 1) {
            s_slow.f[i].x = (int16_t)((i - 1) * SLOW_BASE_GAP);
            s_slow.f[i].y = pos;
        } else {
            s_slow.f[i].x = (int16_t)((i - 1) * SLOW_BASE_GAP + pos);
            s_slow.f[i].y = SLOW_Y;
        }
    }
    s_slow.pos = pos;
}

/* 开始一段新手势：三指在原点落下（2 帧 START），切到 ACTIVE，等第一次推进 */
static void slow_begin(int axis, int dir)
{
    memset(&s_slow, 0, sizeof(s_slow));
    s_slow.active = true;
    s_slow.axis = axis;
    s_slow.dir = dir;
    s_slow.pct = 0;
    for (int i = 0; i < SLOW_N; i++) {
        s_slow.f[i].type = (uint8_t)(2 + i);
        s_slow.f[i].state = GF_START;
        s_slow.f[i].id = (uint8_t)(5 + i);
    }
    slow_apply_pos(slow_pos_of_pct(axis, dir, 0));
    dbg("SLOW begin axis=%s dir=%s at pos=%d", axis == 1 ? "V" : "H",
        slow_dir_label(axis, dir), s_slow.pos);
    gf_send_ts(s_slow.f, SLOW_N, 8, 0, 64);
    gf_send_ts(s_slow.f, SLOW_N, 8, 0, 64);
    for (int i = 0; i < SLOW_N; i++) s_slow.f[i].state = GF_ACTIVE;
    s_slow.last_frame_tick = xTaskGetTickCount();
    s_slow.last_cmd_tick = s_slow.last_frame_tick;
}

/* 从当前进度平滑移动到 target_pct（约 8 单位/帧，8ms 一帧），到位后停留（不抬手） */
static void slow_move_to(int target_pct)
{
    int16_t target_pos = slow_pos_of_pct(s_slow.axis, s_slow.dir, target_pct);
    int delta = (int)target_pos - (int)s_slow.pos;
    int steps = (delta >= 0 ? delta : -delta) / SLOW_UNITS_PER_STEP;
    if (steps < 4) steps = 4;
    if (steps > 120) steps = 120;
    dbg("SLOW move %d%%->%d%% axis=%s dir=%s pos=%d->%d frames=%d",
        s_slow.pct, target_pct, s_slow.axis == 1 ? "V" : "H",
        slow_dir_label(s_slow.axis, s_slow.dir), s_slow.pos, target_pos, steps);
    int16_t start_pos = s_slow.pos;
    for (int i = 1; i <= steps; i++) {
        slow_apply_pos((int16_t)(start_pos + (int)delta * i / steps));
        gf_send_ts(s_slow.f, SLOW_N, 8, 0, 64);
    }
    slow_apply_pos(target_pos);
    s_slow.pct = target_pct;
    s_slow.last_frame_tick = xTaskGetTickCount();
    s_slow.last_cmd_tick = s_slow.last_frame_tick;
}

/* 静止保持帧：位置/状态不变，时间戳按距上一帧的真实毫秒数推进 */
static void slow_hold_tick(void)
{
    TickType_t now = xTaskGetTickCount();
    int dt_ms = (int)((now - s_slow.last_frame_tick) * portTICK_PERIOD_MS);
    if (dt_ms < 1) dt_ms = 1;
    if (dt_ms > 60) dt_ms = 60;
    gf_send_ts(s_slow.f, SLOW_N, 0, 0, dt_ms * 8);
    s_slow.last_frame_tick = xTaskGetTickCount();
}

/* 抬手结束当前段（why 仅用于日志）；flip=1 时：横向下一段换方向；纵向完成后 BOOT 模式回到横向 */
static void slow_end(const char *why, bool flip)
{
    if (!s_slow.active) return;
    int pct = s_slow.pct, axis = s_slow.axis, dir = s_slow.dir;
    gf_lift(s_slow.f, SLOW_N, 0);
    s_slow.active = false;
    s_slow.pct = 0;
    s_slow_boot_idx = 0;
    if (flip) {
        if (axis == 1) {
            s_slow_mode = 0;
        } else {
            s_slow_next_dir = -dir;
        }
    }
    dbg("SLOW end (%s) pct=%d axis=%s dir=%s mode=%s next=%s", why, pct,
        axis == 1 ? "V" : "H", slow_dir_label(axis, dir),
        s_slow_mode == 1 ? "up" : "side",
        s_slow_mode == 1 ? "U" : (s_slow_next_dir > 0 ? "R" : "L"));
}

/* 处理一次"推进到 pct 并保持" / 释放 / 取消请求
 * dir_req: 0=自动(BOOT 轴模式) 1=右 2=左 3=上 4=下；只在开始新一段时生效 */
static void slow_handle_req(int req, int dir_req)
{
    if (req >= 1 && req <= 100) {
        if (!s_slow.active) {
            int axis, dir;
            if (dir_req == 3) { axis = 1; dir = +1; }
            else if (dir_req == 4) { axis = 1; dir = -1; }
            else if (dir_req == 1) { axis = 0; dir = +1; }
            else if (dir_req == 2) { axis = 0; dir = -1; }
            else if (s_slow_mode == 1) { axis = 1; dir = +1; }
            else { axis = 0; dir = s_slow_next_dir; }
            slow_begin(axis, dir);
        }
        slow_move_to(req);
        dbg("SLOW hold pct=%d", s_slow.pct);
    } else if (req == 101) {
        if (s_slow.active) {
            slow_end("release", s_slow.pct >= 50);
        } else {
            dbg("SLOW release ignored (not active)");
        }
    } else if (req == 102) {
        if (s_slow.active) {
            slow_end("abort", false);
        } else {
            dbg("SLOW abort ignored (not active)");
        }
    }
}

/* BOOT 按键一步：按 SLOW_BOOT_STEPS 表推进；最后一步到 100% 后短暂保持再松开 */
static void slow_boot_step(void)
{
    const int n_steps = (int)(sizeof(SLOW_BOOT_STEPS) / sizeof(SLOW_BOOT_STEPS[0]));
    if (!s_slow.active) s_slow_boot_idx = 0;
    if (s_slow_boot_idx >= n_steps) s_slow_boot_idx = 0;
    int target = SLOW_BOOT_STEPS[s_slow_boot_idx];
    bool last = (s_slow_boot_idx == n_steps - 1);
    s_slow_boot_idx++;
    dbg("SLOW boot step %d/%d -> %d%%", s_slow_boot_idx, n_steps, target);
    slow_handle_req(target, 0);
    if (last) {
        for (int i = 0; i < 12; i++) gf_send_ts(s_slow.f, SLOW_N, 10, 0, 80); // 100% 保持 ~120ms
        slow_end("complete", true);
    }
}

/* 按编号执行 6 个演示手势(0..5)，BOOT 键和主机命令(Feature 0xE1 mode=3)共用 */
static void run_gesture_action(const char *prefix, int which)
{
    char name[48];
    switch (which & 7) {
    case 0: snprintf(name, sizeof(name), "%s-pinch-out", prefix);        gesture_pinch(name, 1200, 4000, 80, 8); break;
    case 1: snprintf(name, sizeof(name), "%s-pinch-in", prefix);         gesture_pinch(name, 4000, 1200, 80, 8); break;
    case 2: snprintf(name, sizeof(name), "%s-3f-horiz-half", prefix);    gesture_slide_n(name, 3, 0, -400, 600, 40, 8, 1); break;
    case 3: snprintf(name, sizeof(name), "%s-4f-vert-half", prefix);     gesture_slide_n(name, 4, 1, -1200, 300, 50, 8, 1); break;
    case 4: snprintf(name, sizeof(name), "%s-3f-horiz-full", prefix);    gesture_slide_n(name, 3, 0, -1200, 1600, 70, 8, 0); break;
    default: snprintf(name, sizeof(name), "%s-4f-vert-full", prefix);    gesture_slide_n(name, 4, 1, -1200, 900, 60, 8, 0); break;
    }
}

/* 未进入多触点模式时的兼容鼠标报告（报告 ID 0x02，7 字节） */
static void run_mouse_fallback(void)
{
    dbg("MOUSE fallback (MT not enabled)");
    uint8_t rep[7] = {0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00};
    for (int i = 0; i < 20; i++) {
        for (int k = 0; k < 50 && !tud_hid_n_ready(0); k++) vTaskDelay(1);
        tud_hid_n_report(0, 0x02, rep, sizeof(rep));
        delay_ms(20);
    }
    dbg("MOUSE fallback done");
}

/* ---------------- 主任务 ---------------- */
/* 2026-12-15 修正2: 实测发现 macOS 的 AppleMultitouchTrackpadHIDEventDriver 在收到
 * 第一条输入报告前只发 GET F00 然后就停住，SET F01/F02 握手要等设备"开口"才继续；
 * 真实 MT2 以 ReportInterval=8000us(125Hz) 持续上报空闲帧。这里改为空闲时每 20ms
 * 补一帧 GONE 心跳(模拟真实设备的连续数据流)，同时把 MT 启用后的自动测试改成
 * 一组固定脚本(不再依赖按键)，便于一次烧录定位"哪种手势被接受"。 */
static void probe_task(void *arg)
{
    (void)arg;
    int boot_count = 0;
    bool auto_done = false;
    bool timeout_logged = false;
    bool was_mounted = false;
    bool hb_logged = false;
    TickType_t mounted_at = 0;
    int prev_level = 1;

    while (1) {
        bool mounted = tud_mounted();
        if (!mounted) {
            if (was_mounted) dbg("USB unmounted");
            was_mounted = false;
            auto_done = false;
            timeout_logged = false;
            hb_logged = false;
            prev_level = 1;
            s_slow.active = false;
            s_slow.pct = 0;
            s_slow_boot_idx = 0;
            s_slow_next_dir = -1;
            delay_ms(50);
            continue;
        }
        if (!was_mounted) {
            was_mounted = true;
            mounted_at = xTaskGetTickCount();
            s_last_tx = mounted_at;
            dbg("MOUNTED");
        }

        /* 空闲心跳：只在 MT 还没启用时发(叫醒驱动完成握手)；MT 启用后停掉，
         * 避免持续 GONE 帧干扰驱动状态机(bt2usb 空闲时也是静默)。 */
        TickType_t now = xTaskGetTickCount();
        if (!s_mt_enabled && !s_slow.active && (now - s_last_tx) >= pdMS_TO_TICKS(20)) {
            if (!hb_logged) { hb_logged = true; dbg("HEARTBEAT start (idle GONE frames)"); }
            send_tpl(TPL_GONE);
        }

        if (!auto_done) {
            if (s_mt_enabled) {
                TickType_t en_at = s_mt_enabled_at;
                if ((xTaskGetTickCount() - en_at) > pdMS_TO_TICKS(2500)) {
                    auto_done = true;
                    dbg("SLOW-SWIPE firmware ready: BOOT=step 10/15/25/35/40/45/50/55/60/70/80/90/100%, host 'mt2_cmd.py slow N'");
                }
            } else if (!timeout_logged && (xTaskGetTickCount() - mounted_at) > pdMS_TO_TICKS(20000)) {
                timeout_logged = true;
                dbg("AUTO timeout 20s: MT never enabled (slow swipe needs MT on)");
            }
        }

        /* 慢速三指：保持接触期间每轮补一帧静止保持帧（~100Hz，时间戳按真实间隔走） */
        if (s_slow.active && !s_slow_req) {
            slow_hold_tick();
        }

        int level = gpio_get_level(APP_BUTTON);
        if (prev_level == 1 && level == 0) {
            boot_count++;
            dbg("BOOT #%d mt=%d slow=%d", boot_count, s_mt_enabled, (int)s_slow.active);
            if (s_mt_enabled) {
                slow_boot_step();
            } else {
                dbg("BOOT ignored: MT not enabled yet");
            }
        }
        /* 主机命令：慢速三指分段(Feature 0xE1 mode=4) */
        {
            int sreq = s_slow_req;
            if (sreq) {
                int dir_req = s_slow_dir_req;
                s_slow_req = 0;
                slow_handle_req(sreq, dir_req);
            }
        }
        /* 主机命令触发手势(Feature 0xE1 mode=3, 第二字节 1..6) */
        {
            int req = s_req_action;
            if (req) {
                s_req_action = 0;
                if (req >= 1 && req <= 6) {
                    if (s_slow.active) slow_end("pre-gesture-abort", false);
                    dbg("REQ gesture #%d start mt=%d", req, s_mt_enabled);
                    run_gesture_action("req", req - 1);
                    dbg("REQ gesture #%d done", req);
                }
            }
        }
        /* 慢速三指空闲超时：20s 无推进则原地抬手（系统按当前进度决定回弹/完成） */
        if (s_slow.active && (xTaskGetTickCount() - s_slow.last_cmd_tick) > pdMS_TO_TICKS(SLOW_IDLE_TIMEOUT_MS)) {
            slow_end("idle-timeout", s_slow.pct >= 50);
        }
        prev_level = level;
        delay_ms(10);
    }
}

/* 主机命令任务：响应 Feature 0xE1 的重启请求（独立任务，手势序列阻塞时也能立即生效） */
static void cmd_task(void *arg)
{
    (void)arg;
    while (1) {
        int mode = s_reboot_req;
        if (mode) {
            s_reboot_req = 0;
            dbg("REBOOT mode=%d (%s)", mode, mode == 1 ? "download" : "app");
            vTaskDelay(pdMS_TO_TICKS(200)); // 等 Feature 传输和日志写完
            if (mode == 1) {
                REG_SET_BIT(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
            }
            esp_restart();
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void app_main(void)
{
    const gpio_config_t boot_button_config = {
        .pin_bit_mask = BIT64(APP_BUTTON),
        .mode = GPIO_MODE_INPUT,
        .intr_type = GPIO_INTR_DISABLE,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&boot_button_config));

    dbg("BOOT firmware v0.2 mt2-emu");

    tinyusb_config_t tusb_cfg = TINYUSB_DEFAULT_CONFIG();
    tusb_cfg.descriptor.device = &mt2_device_desc;
    tusb_cfg.descriptor.full_speed_config = mt2_config_desc;
    tusb_cfg.descriptor.string = mt2_strings;
    tusb_cfg.descriptor.string_count = sizeof(mt2_strings) / sizeof(mt2_strings[0]);

    ESP_ERROR_CHECK(tinyusb_driver_install(&tusb_cfg));
    ESP_LOGI(TAG, "TinyUSB MT2 emulation initialized");

    xTaskCreate(probe_task, "touch_probe", 6144, NULL, 5, NULL);
    xTaskCreate(cmd_task, "cmd_task", 3072, NULL, 6, NULL);
}
