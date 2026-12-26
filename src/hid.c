#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <wchar.h>
#include "protocols/generic_hid.h"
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
/* Each HID collection gets a stable identity from its PnP device instance. */
static BOOL contains_text(const WCHAR *text, const WCHAR *part)
{
    size_t length = wcslen(part);

    for (const WCHAR *position = text; *position != L'\0'; position++)
    {
        if (_wcsnicmp(position, part, length) == 0)
            return TRUE;
    }

    return FALSE;
}

static BOOL receiver_name(const WCHAR *name)
{
    static const WCHAR *const markers[] = {
        L"receiver", L"dongle", L"2.4g", L"2.4 ghz",
        L"wireless adapter", L"wireless device",
        L"unifying", L"logi bolt", L"lightspeed receiver"
    };

    for (size_t i = 0; i < ARRAYSIZE(markers); i++)
    {
        if (contains_text(name, markers[i]))
            return TRUE;
    }

    return FALSE;
}

/* Walk the actual PnP hierarchy: Bluetooth devices may ultimately sit
   behind a USB Bluetooth radio, so reject Bluetooth nodes before USB. */
static BOOL usb_parent(
    DEVINST node,
    WCHAR *receiverDescription,
    ULONG descriptionSize)
{
    BOOL usbFound = FALSE;

    for (int depth = 0; depth < 24; depth++)
    {
        WCHAR id[MAX_DEVICE_ID_LEN] = {0};

        if (CM_Get_Device_IDW(
                node, id, ARRAYSIZE(id), 0) != CR_SUCCESS)
        {
            break;
        }

        if (_wcsnicmp(id, L"BTH", 3) == 0)
            return FALSE;

        if (_wcsnicmp(id, L"USB\\VID_", 8) == 0)
        {
            usbFound = TRUE;

            // Prefer the physical USB device, above its composite interfaces.
            if (!contains_text(id, L"&MI_"))
            {
                DEVPROPTYPE type = 0;
                ULONG size = descriptionSize;

                if (CM_Get_DevNode_PropertyW(
                        node, &DEVPKEY_Device_BusReportedDeviceDesc,
                        &type, (PBYTE)receiverDescription, &size, 0
                    ) != CR_SUCCESS || type != DEVPROP_TYPE_STRING)
                {
                    receiverDescription[0] = L'\0';
                }

                return TRUE;
            }
        }

        DEVINST parent;

        if (CM_Get_Parent(&parent, node, 0) != CR_SUCCESS)
            break;

        node = parent;
    }

    return usbFound;
}

static BatteryDeviceKind infer_kind(
    const HIDP_CAPS *caps,
    const WCHAR *name)
{
    if (caps->UsagePage == 0x01)
    {
        if (caps->Usage == 0x01 || caps->Usage == 0x02)
            return BATTERY_MOUSE;

        if (caps->Usage == 0x06 || caps->Usage == 0x07)
            return BATTERY_KEYBOARD;

        if (caps->Usage == 0x04 || caps->Usage == 0x05)
            return BATTERY_CONTROLLER;
    }

    if (contains_text(name, L"headset") ||
        contains_text(name, L"headphone") ||
        contains_text(name, L"earbud"))
    {
        return BATTERY_HEADSET;
    }

    if (contains_text(name, L"mouse") || contains_text(name, L"trackball"))
        return BATTERY_MOUSE;

    if (contains_text(name, L"keyboard"))
        return BATTERY_KEYBOARD;

    if (contains_text(name, L"controller") || contains_text(name, L"gamepad"))
        return BATTERY_CONTROLLER;

    return BATTERY_GENERIC;
}

static void set_reading_name(BatteryReading *reading, const WCHAR *name)
{
    wcsncpy(reading->name, name, ARRAYSIZE(reading->name) - 1);
    reading->name[ARRAYSIZE(reading->name) - 1] = L'\0';
}

static BOOL print_hid_info(const WCHAR *path, DEVINST node)
{
    BatteryReading reading = {0};
    reading.battery = -1;

    if (CM_Get_Device_IDW(
            node, reading.instanceId, ARRAYSIZE(reading.instanceId), 0
        ) != CR_SUCCESS)
    {
        return FALSE;
    }

    WCHAR receiverDescription[BATTERY_NAME_CAPACITY] = {0};

    if (!usb_parent(node, receiverDescription, sizeof(receiverDescription)))
        return FALSE;

    receiverDescription[ARRAYSIZE(receiverDescription) - 1] = L'\0';

    HANDLE device = CreateFileW(
        path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_EXISTING, 0, NULL
    );

    if (device == INVALID_HANDLE_VALUE)
        return FALSE;

    HIDD_ATTRIBUTES attributes = {0};
    attributes.Size = sizeof(HIDD_ATTRIBUTES);

    if (!HidD_GetAttributes(device, &attributes))
    {
        CloseHandle(device);
        return FALSE;
    }

    WCHAR productName[BATTERY_NAME_CAPACITY] = {0};

    if (!HidD_GetProductString(device, productName, sizeof(productName)))
        productName[0] = L'\0';

    productName[ARRAYSIZE(productName) - 1] = L'\0';

    PHIDP_PREPARSED_DATA preparsedData = NULL;

    if (!HidD_GetPreparsedData(device, &preparsedData))
    {
        CloseHandle(device);
        return FALSE;
    }

    HIDP_CAPS caps = {0};

    if (HidP_GetCaps(preparsedData, &caps) != HIDP_STATUS_SUCCESS)
    {
        HidD_FreePreparsedData(preparsedData);
        CloseHandle(device);
        return FALSE;
    }

    BOOL recognized = FALSE;

    // Prefer a confirmed vendor protocol over standardized HID fallback.
    for (size_t i = 0; i < ARRAYSIZE(protocols); i++)
    {
        const BatteryProtocol *protocol = protocols[i];

        if (attributes.VendorID == protocol->vendorId &&
            attributes.ProductID == protocol->productId &&
            caps.UsagePage == protocol->usagePage &&
            caps.Usage == protocol->usage &&
            caps.InputReportByteLength == protocol->inputReportLength &&
            caps.OutputReportByteLength == protocol->outputReportLength)
        {
            const WCHAR *modelName = NULL;

            // Metadata access is complete. Release this handle before the
            // vendor protocol opens its own read/write handle.
            HidD_FreePreparsedData(preparsedData);
            preparsedData = NULL;
            CloseHandle(device);
            device = INVALID_HANDLE_VALUE;

            reading.kind = protocol->kind;
            reading.battery = protocol->readBattery(path, &modelName);

            if (modelName != NULL)
                set_reading_name(&reading, modelName);
            else if (productName[0] != L'\0')
                set_reading_name(&reading, productName);
            else
                set_reading_name(&reading, protocol->name);

            recognized = TRUE;
            break;
        }
    }

    // The fallback requires evidence of a wireless receiver in its names
    // or standard wireless HID controls. Never guess a vendor command.
    if (!recognized &&
        (receiver_name(productName) || receiver_name(receiverDescription) ||
         has_hid_wireless_controls(preparsedData)) &&
        caps.UsagePage != 0x84 && caps.UsagePage != 0x85)
    {
        recognized = read_generic_hid_battery(
            path, preparsedData, &caps, &reading.battery
        );

        if (recognized)
        {
            const WCHAR *name = productName[0] != L'\0'
                ? productName
                : receiverDescription;

            set_reading_name(&reading,
                             name[0] != L'\0' ? name : L"USB HID receiver");
            reading.kind = infer_kind(&caps, name);
        }
    }

    if (preparsedData != NULL)
        HidD_FreePreparsedData(preparsedData);

    if (device != INVALID_HANDLE_VALUE)
        CloseHandle(device);

    if (!recognized)
        return FALSE;

    tray_publish(&reading);

    if (reading.battery >= 0)
        printf("%ls: %d%%\n", reading.name, reading.battery);
    else
        printf("%ls: unavailable\n", reading.name);

    return TRUE;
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

        // Получаем путь HID-интерфейса и его PnP-устройство
        SP_DEVINFO_DATA deviceInfo = {0};
        deviceInfo.cbSize = sizeof(deviceInfo);

        if (SetupDiGetDeviceInterfaceDetailW(
            devices,
            &interfaceData,
            detail,
            requiredSize,
            NULL,
            &deviceInfo))
        {
            if (print_hid_info(detail->DevicePath, deviceInfo.DevInst))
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
