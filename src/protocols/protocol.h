//
// Created by User on 26.12.2026.
//

#ifndef BATTERY_APP_PROTOCOL_H
#define BATTERY_APP_PROTOCOL_H

#include <windows.h>

typedef struct
{
    const char *name;

    USHORT vendorId;
    USHORT productId;
    USHORT usagePage;
    USHORT usage;

    USHORT inputReportLength;
    USHORT outputReportLength;

    int (*readBattery)(const WCHAR *path);

} BatteryProtocol;

extern const BatteryProtocol PROTOCOL_X3;
extern const BatteryProtocol PROTOCOL_HS5;

#endif //BATTERY_APP_PROTOCOL_H