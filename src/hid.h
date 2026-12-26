//
// Created by User on 26.12.2026.
//

#ifndef BATTERY_APP_HID_H
#define BATTERY_APP_HID_H

#include <windows.h>

int hid(void);

BOOL transfer_hid(
    HANDLE device,
    BYTE *buffer,
    DWORD size,
    BOOL writeOperation,
    DWORD *transferred
);

#endif //BATTERY_APP_HID_H