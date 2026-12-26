#include "protocol.h"
#include "../hid.h"
#include <stdio.h>

static int read_x3_battery(const WCHAR *path)
{
    HANDLE device = CreateFileW(
        path,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED,
        NULL
    );

    if (device == INVALID_HANDLE_VALUE)
        return -1;

    int battery = -1;
    int previousLevel = -1;

    for (int i = 0; i < 6; i++)
    {
        BYTE response[5] = {0};
        DWORD transferred = 0;

        if (!transfer_hid(
            device,
            response,
            sizeof(response),
            FALSE,
            &transferred))
        {
            continue;
        }

        if (transferred == 5 &&
            response[0] == 0x03 &&
            response[1] == 0x10 &&
            response[2] == 0x40 &&
            response[4] <= 10)
        {
            int level = response[4] * 10;

            if (level == previousLevel)
            {
                battery = level;
                break;
            }

            previousLevel = level;
        }
    }

    CloseHandle(device);

    return battery;
}

const BatteryProtocol PROTOCOL_X3 = {
    .name = "Attack Shark X3",
    .vendorId = 0x1D57,
    .productId = 0xFA60,
    .usagePage = 0x000A,
    .usage = 0x0000,
    .inputReportLength = 5,
    .outputReportLength = 0,
    .readBattery = read_x3_battery
};