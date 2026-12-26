#ifndef BATTERY_APP_GENERIC_HID_H
#define BATTERY_APP_GENERIC_HID_H

#include <windows.h>
#include <hidsdi.h>
#include <hidpi.h>

// Some receivers have a generic USB product name but explicitly advertise
// Wireless Channel or Wireless ID in the HID descriptor.
BOOL has_hid_wireless_controls(PHIDP_PREPARSED_DATA preparsedData);

// Returns TRUE only when the descriptor explicitly advertises a standard
// battery value. In that case battery may still be -1 if the receiver sleeps.
BOOL read_generic_hid_battery(
    const WCHAR *path,
    PHIDP_PREPARSED_DATA preparsedData,
    const HIDP_CAPS *caps,
    int *battery
);

#endif //BATTERY_APP_GENERIC_HID_H