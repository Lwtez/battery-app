#include <windows.h>
#include <stdio.h>
#include <setupapi.h>
#include <initguid.h>
#include <usbiodef.h>
#include <cfgmgr32.h>
#include <wchar.h>
#include <devpkey.h>

//
//Получение списка подключённых USB-устройств.
//

int usb(void){

    HDEVINFO devices = SetupDiGetClassDevsW(
        &GUID_DEVINTERFACE_USB_DEVICE,
        NULL,
        NULL,
        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE
    );

    if (devices == INVALID_HANDLE_VALUE){
        printf("Error: %lu\n", GetLastError());
        return 1;
    }

    printf("USB devices list received\n");

    for (DWORD i = 0; ; i++){
        SP_DEVINFO_DATA deviceInfo = {0};
        deviceInfo.cbSize = sizeof(SP_DEVINFO_DATA);

        if (!SetupDiEnumDeviceInfo(devices, i, &deviceInfo))
        {
            if (GetLastError() != ERROR_NO_MORE_ITEMS)
            {
                printf("Enumeration error: %lu\n", GetLastError());
            }

            break;
        }

        WCHAR instanceId[MAX_DEVICE_ID_LEN];

        if (SetupDiGetDeviceInstanceIdW(
            devices,
            &deviceInfo,
            instanceId,
            MAX_DEVICE_ID_LEN,
            NULL))
        {
            unsigned int vid;
            unsigned int pid;

            WCHAR *position = wcsstr(instanceId, L"VID_");

            if (position != NULL &&
                swscanf(position, L"VID_%4x&PID_%4x", &vid, &pid) == 2)
            {
                WCHAR name[256];
                DEVPROPTYPE propertyType;

                const WCHAR *displayName = L"Unknown";

                if (SetupDiGetDevicePropertyW(
                    devices,
                    &deviceInfo,
                    &DEVPKEY_Device_BusReportedDeviceDesc,
                    &propertyType,
                    (PBYTE)name,
                    sizeof(name),
                    NULL,
                    0) && propertyType == DEVPROP_TYPE_STRING)
                {
                    displayName = name;
                }

                printf("VID: %04X  PID: %04X  Name: %ls\n",
                       vid, pid, displayName);
            }
        }
    }

    SetupDiDestroyDeviceInfoList(devices);

    return 0;
}
