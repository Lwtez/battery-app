#include "protocol.h"
#include "../hid.h"

static int read_hs5_battery(const WCHAR *path)
{
    HANDLE device = CreateFileW(
        path,
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED,
        NULL
    );

    if (device == INVALID_HANDLE_VALUE)
        return -1;

    BYTE request[64] = {0x55, 0x65, 0x01};
    BYTE response[64] = {0};

    DWORD transferred = 0;
    int battery = -1;

    if (transfer_hid(
            device,
            request,
            sizeof(request),
            TRUE,
            &transferred) &&
        transferred == sizeof(request))
    {
        if (transfer_hid(
            device,
            response,
            sizeof(response),
            FALSE,
            &transferred))
        {
            if (transferred >= 4 &&
                response[0] == 0x55 &&
                response[1] == 0x65 &&
                response[2] == 0x01 &&
                response[3] <= 100)
            {
                battery = response[3];
            }
        }
    }

    CloseHandle(device);

    return battery;
}

const BatteryProtocol PROTOCOL_HS5 = {
    .name = "HS5",
    .vendorId = 0x10D6,
    .productId = 0xB011,
    .usagePage = 0xFF90,
    .usage = 0x0001,
    .inputReportLength = 64,
    .outputReportLength = 64,
    .readBattery = read_hs5_battery
};