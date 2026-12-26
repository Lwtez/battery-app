//
// Created by User on 26.12.2026.
//

#ifndef BATTERY_APP_TRAY_H
#define BATTERY_APP_TRAY_H

#include <windows.h>
#include "protocols/protocol.h"

int tray_run(void);

void tray_begin_cycle(void);

void tray_publish(
    const BatteryProtocol *protocol,
    int battery
);

void tray_end_cycle(BOOL success);

#endif //BATTERY_APP_TRAY_H