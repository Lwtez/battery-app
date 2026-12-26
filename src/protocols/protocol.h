#ifndef BATTERY_APP_PROTOCOL_H
#define BATTERY_APP_PROTOCOL_H

#include <windows.h>

#define BATTERY_ID_CAPACITY 256
#define BATTERY_NAME_CAPACITY 128

typedef enum
{
    BATTERY_GENERIC,
    BATTERY_MOUSE,
    BATTERY_HEADSET,
    BATTERY_KEYBOARD,
    BATTERY_CONTROLLER
} BatteryDeviceKind;

typedef struct
{
    WCHAR instanceId[BATTERY_ID_CAPACITY];
    WCHAR name[BATTERY_NAME_CAPACITY];
    BatteryDeviceKind kind;
    int battery;
} BatteryReading;

typedef struct
{
    const WCHAR *name;
    BatteryDeviceKind kind;

    USHORT vendorId;
    USHORT productId;
    USHORT usagePage;
    USHORT usage;
    USHORT inputReportLength;
    USHORT outputReportLength;

    // modelName may identify a device behind an otherwise generic receiver.
    int (*readBattery)(const WCHAR *path, const WCHAR **modelName);
} BatteryProtocol;

extern const BatteryProtocol PROTOCOL_X3;
extern const BatteryProtocol PROTOCOL_HS5;

#endif