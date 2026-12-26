#include <windows.h>
#include <stdio.h>

#include "hid.h"
#include "tray.h"

#define POLL_INTERVAL_MS 60000

unsigned __stdcall battery_monitor(void *context)
{
    HANDLE stopEvent = (HANDLE)context;

    while (WaitForSingleObject(stopEvent, 0) == WAIT_TIMEOUT)
    {
        ULONGLONG startTime = GetTickCount64();

        tray_begin_cycle();

        int result = hid();

        tray_end_cycle(result == 0);

        ULONGLONG elapsed =
            GetTickCount64() - startTime;

        DWORD delay = elapsed < POLL_INTERVAL_MS
            ? (DWORD)(POLL_INTERVAL_MS - elapsed)
            : 0;

        if (WaitForSingleObject(stopEvent, delay)
            != WAIT_TIMEOUT)
        {
            break;
        }
    }

    return 0;
}