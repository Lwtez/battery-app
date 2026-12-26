#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include "tray.h"

#include "hid.h"
#include "protocols/protocol.h"

// Список поддерживаемых протоколов
static const BatteryProtocol *const protocols[] = {
    &PROTOCOL_X3,
    &PROTOCOL_HS5
};

// Обмен HID-отчётами
BOOL transfer_hid(
    HANDLE device,
    BYTE *buffer,
    DWORD size,
    BOOL writeOperation,
    DWORD *transferred)
{
    OVERLAPPED operation = {0};

    operation.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);

    if (operation.hEvent == NULL)
        return FALSE;

    BOOL result;

    if (writeOperation)
    {
        result = WriteFile(
            device, buffer, size, NULL, &operation
        );
    }
    else
    {
        result = ReadFile(
            device, buffer, size, NULL, &operation
        );
    }

    if (!result && GetLastError() == ERROR_IO_PENDING)
    {
        if (WaitForSingleObject(operation.hEvent, 2000)
            != WAIT_OBJECT_0)
        {
            CancelIoEx(device, &operation);

            GetOverlappedResult(
                device, &operation, transferred, TRUE
            );

            CloseHandle(operation.hEvent);
            return FALSE;
        }

        result = TRUE;
    }

    if (result)
    {
        result = GetOverlappedResult(
            device, &operation, transferred, FALSE
        );
    }

    CloseHandle(operation.hEvent);

    return result;
}

// Получение характеристик и поиск протокола устройства
static BOOL print_hid_info(const WCHAR *path)
{
    HANDLE device = CreateFileW(
        path,
        0,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_EXISTING,
        0,
        NULL
    );

    if (device == INVALID_HANDLE_VALUE)
        return FALSE;

    // Получаем VID и PID
    HIDD_ATTRIBUTES attributes = {0};
    attributes.Size = sizeof(HIDD_ATTRIBUTES);

    if (!HidD_GetAttributes(device, &attributes))
    {
        CloseHandle(device);
        return FALSE;
    }

    // Получаем описание HID-интерфейса
    PHIDP_PREPARSED_DATA preparsedData = NULL;

    if (!HidD_GetPreparsedData(device, &preparsedData))
    {
        CloseHandle(device);
        return FALSE;
    }

    // Получаем характеристики HID-интерфейса
    HIDP_CAPS caps = {0};

    NTSTATUS status = HidP_GetCaps(preparsedData, &caps);

    HidD_FreePreparsedData(preparsedData);
    CloseHandle(device);

    if (status != HIDP_STATUS_SUCCESS)
        return FALSE;

    // Перебираем поддерживаемые протоколы
    for (size_t i = 0;
         i < sizeof(protocols) / sizeof(protocols[0]);
         i++)
    {
        const BatteryProtocol *protocol = protocols[i];

        // Проверяем соответствие характеристик
        if (attributes.VendorID == protocol->vendorId &&
            attributes.ProductID == protocol->productId &&
            caps.UsagePage == protocol->usagePage &&
            caps.Usage == protocol->usage &&
            caps.InputReportByteLength ==
                protocol->inputReportLength &&
            caps.OutputReportByteLength ==
                protocol->outputReportLength)
        {
            // Вызываем обработчик нужного протокола
            int battery = protocol->readBattery(path);
            tray_publish(protocol, battery);

            if (battery >= 0)
            {
                printf("%s: %d%%\n",
                       protocol->name, battery);
            }
            else
            {
                printf("%s: unavailable\n", protocol->name);
            }

            return TRUE;
        }
    }

    return FALSE;
}

// Обнаружение HID-интерфейсов
int hid(void)
{
    GUID hidGuid;
    HidD_GetHidGuid(&hidGuid);

    HDEVINFO devices = SetupDiGetClassDevsW(
        &hidGuid,
        NULL,
        NULL,
        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE
    );

    if (devices == INVALID_HANDLE_VALUE)
    {
        printf("HID error: %lu\n", GetLastError());
        return 1;
    }

    BOOL found = FALSE;
    int result = 0;

    // Перебираем HID-интерфейсы
    for (DWORD i = 0; ; i++)
    {
        SP_DEVICE_INTERFACE_DATA interfaceData = {0};

        interfaceData.cbSize =
            sizeof(SP_DEVICE_INTERFACE_DATA);

        if (!SetupDiEnumDeviceInterfaces(
            devices,
            NULL,
            &hidGuid,
            i,
            &interfaceData))
        {
            DWORD error = GetLastError();

            if (error != ERROR_NO_MORE_ITEMS)
            {
                printf("Enumeration error: %lu\n", error);
                result = 1;
            }

            break;
        }

        // Определяем необходимый размер буфера
        DWORD requiredSize = 0;

        SetupDiGetDeviceInterfaceDetailW(
            devices,
            &interfaceData,
            NULL,
            0,
            &requiredSize,
            NULL
        );

        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
            requiredSize == 0)
        {
            continue;
        }

        // Выделяем память для информации об интерфейсе
        SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail =
            malloc(requiredSize);

        if (detail == NULL)
        {
            printf("Memory allocation error\n");

            SetupDiDestroyDeviceInfoList(devices);
            return 1;
        }

        detail->cbSize =
            sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

        // Получаем путь HID-интерфейса
        if (SetupDiGetDeviceInterfaceDetailW(
            devices,
            &interfaceData,
            detail,
            requiredSize,
            NULL,
            NULL))
        {
            // Проверяем интерфейс и получаем заряд
            if (print_hid_info(detail->DevicePath))
            {
                found = TRUE;
            }
        }

        free(detail);
    }

    SetupDiDestroyDeviceInfoList(devices);

    if (!found && result == 0)
    {
        printf("No supported devices found\n");
    }

    return result;
}