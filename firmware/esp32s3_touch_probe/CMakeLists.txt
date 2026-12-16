cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# TinyUSB 的 HID 控制缓冲默认 64 字节；Apple 的 Feature 0xDB 有 75 字节数据 + 报告 ID，
# 需要更大的 buffer，否则 GET_REPORT 会被截断。
idf_build_set_property(COMPILE_OPTIONS "-DCFG_TUD_HID_BUFSIZE=160" APPEND)

idf_build_set_property(MINIMAL_BUILD ON)
project(esp32s3_touch_probe)
