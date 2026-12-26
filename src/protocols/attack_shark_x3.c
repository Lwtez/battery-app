#include "protocol.h"
#include "../hid.h"

typedef struct
{
    BYTE code;
    BYTE event;
    const WCHAR *name;
    int scale;
} XentaModel;

// Models share the FA60 receiver. The model byte, not the USB PID, selects
// the battery scale. Firmware code 0x10 is shared by several Attack Shark mice.
static const XentaModel models[] = {
    {0x10, 0x40, L"Attack Shark X3 / R1 / X6", 10},
    {0x55, 0x40, L"Attack Shark X11", 1},
    {0x4E, 0x40, L"Attack Shark X3 Max", 1},
    {0xE5, 0x40, L"Attack Shark V3 Pro", 1},
    {0x24, 0x40, L"Attack Shark V6", 1},
    {0x30, 0x40, L"Delux M900 Pro", 1},
    {0x3D, 0x40, L"Delux M900 Pro", 1},
    {0x50, 0x41, L"Delux M900 Pro", 1}
};

static const XentaModel *find_model(BYTE code, BYTE event)
{
    for (size_t i = 0; i < sizeof(models) / sizeof(models[0]); i++)
    {
        if (models[i].code == code && models[i].event == event)
            return &models[i];
    }

    return NULL;
}

static int read_xenta_battery(
    const WCHAR *path,
    const WCHAR **modelName)
{
    HANDLE device = CreateFileW(
        path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL
    );

    if (device == INVALID_HANDLE_VALUE)
        return -1;

    int battery = -1;
    int previousLevel = -1;
    const XentaModel *previousModel = NULL;

    for (int attempt = 0; attempt < 6; attempt++)
    {
        BYTE report[5] = {0};
        DWORD received = 0;

        if (!transfer_hid(
                device, report, sizeof(report), FALSE, &received) ||
            received != sizeof(report) || report[0] != 0x03)
        {
            continue;
        }

        const XentaModel *model = find_model(report[1], report[2]);

        if (model == NULL || report[3] < 1 || report[3] > 3 ||
            report[4] > 100 / model->scale)
        {
            continue;
        }

        *modelName = model->name;

        int level = report[4] * model->scale;

        if (previousModel == model && previousLevel == level)
        {
            battery = level;
            break;
        }

        previousModel = model;
        previousLevel = level;
    }

    CloseHandle(device);
    return battery;
}

const BatteryProtocol PROTOCOL_X3 = {
    .name = L"Xenta wireless mouse",
    .kind = BATTERY_MOUSE,
    .vendorId = 0x1D57,
    .productId = 0xFA60,
    .usagePage = 0x000A,
    .usage = 0x0000,
    .inputReportLength = 5,
    .outputReportLength = 0,
    .readBattery = read_xenta_battery
};
