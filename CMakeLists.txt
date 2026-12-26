cmake_minimum_required(VERSION 4.0)
project(battery_app C)

set(CMAKE_C_STANDARD 17)

add_executable(battery_app WIN32
        src/main.c
        src/tray.c
        src/usb.c
        src/hid.c
        src/battery.c
        src/device_registry.c
        src/protocols/protocol.h
        src/protocols/hs5.c
        src/hid.h
        src/protocols/attack_shark_x3.c
        src/tray.h
        src/protocols/generic_hid.c
        src/protocols/generic_hid.h)

target_link_libraries(battery_app PRIVATE setupapi hid shell32 user32 gdi32 cfgmgr32)