#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>
#include <process.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#include "tray.h"

#define WM_SCAN_BEGIN   (WM_APP + 1)
#define WM_BATTERY      (WM_APP + 2)
#define WM_SCAN_END     (WM_APP + 3)
#define WM_TRAY_ICON    (WM_APP + 4)

#define MAX_DEVICES 16
#define LAYOUT_TIMER 1
#define FALLBACK_ICON_ID 1
#define EXIT_COMMAND 1

typedef struct
{
    BatteryReading reading;
    BOOL active;
    BOOL seen;
} TrayDevice;

typedef struct
{
    RECT taskbar;
    RECT notificationArea;
    RECT taskButtons;
} TaskbarLayout;

typedef enum
{
    ICON_MOUSE,
    ICON_HEADSET,
    ICON_KEYBOARD,
    ICON_CONTROLLER,
    ICON_GENERIC
} DeviceIconKind;

static TrayDevice devices[MAX_DEVICES] = {0};
static HWND trayWindow = NULL;
static HANDLE stopEvent = NULL;
static HANDLE worker = NULL;
static UINT taskbarCreatedMessage = 0;
static BOOL fallbackVisible = FALSE;
static BOOL widgetVisible = FALSE;
static BOOL cachedLayoutValid = FALSE;
static TaskbarLayout cachedLayout;

unsigned __stdcall battery_monitor(void *context);

static int max_int(int first, int second)
{
    return first > second ? first : second;
}

/* All pictograms use the same normalized 32 x 32 drawing coordinates. */
static BOOL inside_ellipse(
    double x, double y,
    double cx, double cy,
    double rx, double ry)
{
    double dx = (x - cx) / rx;
    double dy = (y - cy) / ry;

    return dx * dx + dy * dy <= 1.0;
}

static BOOL inside_rounded_rect(
    double x, double y,
    double left, double top,
    double right, double bottom,
    double radius)
{
    if (x < left || x > right || y < top || y > bottom)
        return FALSE;

    double cx = x;
    double cy = y;

    if (x < left + radius)
        cx = left + radius;
    else if (x > right - radius)
        cx = right - radius;

    if (y < top + radius)
        cy = top + radius;
    else if (y > bottom - radius)
        cy = bottom - radius;

    double dx = x - cx;
    double dy = y - cy;

    return dx * dx + dy * dy <= radius * radius;
}

static BOOL near_line(
    double x, double y,
    double x1, double y1,
    double x2, double y2,
    double radius)
{
    double dx = x2 - x1;
    double dy = y2 - y1;
    double t = ((x - x1) * dx + (y - y1) * dy) /
               (dx * dx + dy * dy);

    if (t < 0.0)
        t = 0.0;
    else if (t > 1.0)
        t = 1.0;

    double sx = x - (x1 + t * dx);
    double sy = y - (y1 + t * dy);

    return sx * sx + sy * sy <= radius * radius;
}

static BOOL mouse_body(double x, double y, double inset)
{
    double halfWidth = 10.1 - inset;

    if (y < 10.0)
        return inside_ellipse(x, y, 16.0, 10.0,
                              halfWidth, 5.2 - inset);

    if (y > 22.0)
        return inside_ellipse(x, y, 16.0, 22.0,
                              halfWidth, 8.2 - inset);

    return x >= 16.0 - halfWidth && x <= 16.0 + halfWidth;
}

static BOOL mouse_shape(double x, double y)
{
    BOOL outer = mouse_body(x, y, 0.0);
    BOOL inner = mouse_body(x, y, 2.2);

    if (outer && !inner)
        return TRUE;

    if (outer)
    {
        double dx = (x - 16.0) / 10.1;
        double divider = 15.1 - 1.6 * dx * dx;

        if (x >= 15.0 && x <= 17.0 && y <= divider + 1.0)
            return TRUE;

        if (y >= divider - 1.0 && y <= divider + 1.0)
            return TRUE;
    }

    return near_line(x, y, 16.0, 5.0, 16.0, 3.5, 0.95) ||
           near_line(x, y, 16.0, 3.5, 18.0, 2.1, 0.95) ||
           near_line(x, y, 18.0, 2.1, 17.0, 0.9, 0.95);
}

static BOOL headset_shape(double x, double y)
{
    BOOL band =
        y <= 16.0 &&
        inside_ellipse(x, y, 16.0, 15.8, 14.3, 14.3) &&
        !inside_ellipse(x, y, 16.0, 15.8, 11.6, 11.6);

    BOOL leftSide =
        x >= 1.7 && x <= 4.4 && y >= 15.0 && y <= 24.0;

    BOOL rightSide =
        x >= 27.6 && x <= 30.3 && y >= 15.0 && y <= 24.0;

    BOOL leftCup =
        inside_rounded_rect(x, y, 1.7, 15.3, 10.6, 29.7, 3.8);

    BOOL rightCup =
        inside_rounded_rect(x, y, 21.4, 15.3, 30.3, 29.7, 3.8);

    return band || leftSide || rightSide || leftCup || rightCup;
}

static BOOL generic_shape(double x, double y)
{
    BOOL outer = inside_rounded_rect(x, y, 2.0, 7.0, 27.0, 25.0, 2.5);
    BOOL inner = inside_rounded_rect(x, y, 4.4, 9.4, 24.6, 22.6, 0.5);

    return (outer && !inner) ||
           (x >= 27.0 && x <= 30.0 && y >= 12.0 && y <= 20.0);
}

static BOOL keyboard_shape(double x, double y)
{
    BOOL outer = inside_rounded_rect(x, y, 1.5, 6.5, 30.5, 25.5, 3.0);
    BOOL inner = inside_rounded_rect(x, y, 3.5, 8.5, 28.5, 23.5, 1.0);

    if (outer && !inner)
        return TRUE;

    for (int row = 0; row < 2; row++)
    {
        for (int column = 0; column < 5; column++)
        {
            double left = 5.2 + column * 4.5;
            double top = 10.1 + row * 4.4;

            if (inside_rounded_rect(x, y, left, top,
                                    left + 2.8, top + 2.6, 0.4))
            {
                return TRUE;
            }
        }
    }

    return inside_rounded_rect(x, y, 10.0, 20.0, 22.0, 22.0, 0.7);
}

static BOOL controller_shape(double x, double y)
{
    BOOL outer = inside_rounded_rect(x, y, 2.0, 8.0, 30.0, 26.0, 7.0);
    BOOL inner = inside_rounded_rect(x, y, 4.0, 10.0, 28.0, 24.0, 5.0);

    if (outer && !inner)
        return TRUE;

    BOOL cross = (x >= 8.5 && x <= 10.5 && y >= 12.5 && y <= 21.5) ||
                 (x >= 5.0 && x <= 14.0 && y >= 16.0 && y <= 18.0);

    return cross || inside_ellipse(x, y, 21.0, 14.0, 1.7, 1.7) ||
           inside_ellipse(x, y, 25.0, 19.0, 1.7, 1.7);
}

static DeviceIconKind get_icon_kind(BatteryDeviceKind kind)
{
    switch (kind)
    {
        case BATTERY_MOUSE: return ICON_MOUSE;
        case BATTERY_HEADSET: return ICON_HEADSET;
        case BATTERY_KEYBOARD: return ICON_KEYBOARD;
        case BATTERY_CONTROLLER: return ICON_CONTROLLER;
        default: return ICON_GENERIC;
    }
}

static BOOL device_shape(DeviceIconKind kind, double x, double y)
{
    switch (kind)
    {
        case ICON_MOUSE:
            return mouse_shape(x, y);
        case ICON_HEADSET:
            return headset_shape(x, y);
        case ICON_KEYBOARD:
            return keyboard_shape(x, y);
        case ICON_CONTROLLER:
            return controller_shape(x, y);
        default:
            return generic_shape(x, y);
    }
}

/* Draw a white anti-aliased pictogram into the widget's RGB mask. */
static void draw_pictogram(
    DWORD *pixels,
    int width,
    int height,
    int left,
    int top,
    int size,
    DeviceIconKind kind)
{
    const int samples = 4;

    for (int y = 0; y < size; y++)
    {
        for (int x = 0; x < size; x++)
        {
            if (left + x < 0 || left + x >= width ||
                top + y < 0 || top + y >= height)
            {
                continue;
            }

            unsigned int coverage = 0;

            for (int sy = 0; sy < samples; sy++)
            {
                for (int sx = 0; sx < samples; sx++)
                {
                    double px = (x + (sx + 0.5) / samples) * 32.0 / size;
                    double py = (y + (sy + 0.5) / samples) * 32.0 / size;

                    if (device_shape(kind, px, py))
                        coverage += 255;
                }
            }

            DWORD shade = (coverage + 8) / 16;

            pixels[(top + y) * width + left + x] =
                (shade << 16) | (shade << 8) | shade;
        }
    }
}

static void format_reading(const TrayDevice *device, WCHAR *text, size_t count)
{
    if (device->reading.battery >= 0 && device->reading.battery <= 100)
        swprintf(text, count, L"%d%%", device->reading.battery);
    else
        swprintf(text, count, L"--");
}

/* Read the actual taskbar geometry so we do not cover the task buttons
   or the native notification area. */
static BOOL query_taskbar_layout(TaskbarLayout *layout)
{
    HWND taskbar = FindWindowW(L"Shell_TrayWnd", NULL);

    if (taskbar == NULL || !IsWindowVisible(taskbar) ||
        !GetWindowRect(taskbar, &layout->taskbar))
    {
        return FALSE;
    }

    HWND notificationArea = FindWindowExW(
        taskbar, NULL, L"TrayNotifyWnd", NULL
    );

    HWND rebar = FindWindowExW(
        taskbar, NULL, L"ReBarWindow32", NULL
    );

    HWND taskButtons = NULL;

    if (rebar != NULL)
    {
        taskButtons = FindWindowExW(
            rebar, NULL, L"MSTaskSwWClass", NULL
        );

        if (taskButtons == NULL)
            taskButtons = rebar;
    }

    if (notificationArea == NULL || taskButtons == NULL ||
        !GetWindowRect(notificationArea, &layout->notificationArea) ||
        !GetWindowRect(taskButtons, &layout->taskButtons))
    {
        return FALSE;
    }

    int width = layout->taskbar.right - layout->taskbar.left;
    int height = layout->taskbar.bottom - layout->taskbar.top;

    if (height <= 0 || width <= height ||
        layout->notificationArea.left <= layout->taskbar.left ||
        layout->taskButtons.right < layout->taskbar.left ||
        layout->taskButtons.right > layout->notificationArea.left)
    {
        return FALSE;
    }

    // Hide the widget when the taskbar is mostly off screen (auto-hide).
    HMONITOR monitor = MonitorFromWindow(
        taskbar, MONITOR_DEFAULTTOPRIMARY
    );

    MONITORINFO monitorInfo = {0};
    monitorInfo.cbSize = sizeof(monitorInfo);

    RECT visiblePart;

    if (!GetMonitorInfoW(monitor, &monitorInfo) ||
        !IntersectRect(&visiblePart,
                       &layout->taskbar,
                       &monitorInfo.rcMonitor) ||
        visiblePart.bottom - visiblePart.top < height * 3 / 4)
    {
        return FALSE;
    }

    // A fullscreen foreground window should not have a widget painted
    // over it. Normal maximized windows leave the taskbar outside their rect.
    HWND foreground = GetForegroundWindow();

    if (foreground != NULL &&
        foreground != trayWindow &&
        foreground != taskbar)
    {
        WCHAR className[64] = {0};
        RECT foregroundRect;

        GetClassNameW(foreground, className, ARRAYSIZE(className));

        if (wcscmp(className, L"Progman") != 0 &&
            wcscmp(className, L"WorkerW") != 0 &&
            GetWindowRect(foreground, &foregroundRect) &&
            foregroundRect.left <= monitorInfo.rcMonitor.left &&
            foregroundRect.top <= monitorInfo.rcMonitor.top &&
            foregroundRect.right >= monitorInfo.rcMonitor.right &&
            foregroundRect.bottom >= monitorInfo.rcMonitor.bottom)
        {
            return FALSE;
        }
    }

    return TRUE;
}

static BOOL same_layout(
    const TaskbarLayout *first,
    const TaskbarLayout *second)
{
    return EqualRect(&first->taskbar, &second->taskbar) &&
           EqualRect(&first->notificationArea, &second->notificationArea) &&
           EqualRect(&first->taskButtons, &second->taskButtons);
}

/* Draw the entire widget as one transparent layered window. */
static BOOL render_widget(const TaskbarLayout *layout)
{
    int height = layout->taskbar.bottom - layout->taskbar.top;
    int iconSize = max_int(12, height / 3);
    int fontHeight = max_int(11, height * 28 / 100);
    int padding = max_int(3, height / 12);
    int textGap = max_int(3, height / 12);
    int itemGap = max_int(6, height / 6);

    HDC dc = CreateCompatibleDC(NULL);

    if (dc == NULL)
        return FALSE;

    HFONT font = CreateFontW(
        -fontHeight, 0, 0, 0, FW_NORMAL,
        FALSE, FALSE, FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY,
        DEFAULT_PITCH | FF_SWISS,
        L"Segoe UI"
    );

    if (font == NULL)
    {
        DeleteDC(dc);
        return FALSE;
    }

    HGDIOBJ oldFont = SelectObject(dc, font);

    if (oldFont == NULL || oldFont == HGDI_ERROR)
    {
        DeleteObject(font);
        DeleteDC(dc);
        return FALSE;
    }

    WCHAR texts[MAX_DEVICES][8] = {0};
    SIZE textSizes[MAX_DEVICES] = {0};

    int width = padding * 2;
    int count = 0;

    for (UINT i = 0; i < MAX_DEVICES; i++)
    {
        if (!devices[i].active)
            continue;

        format_reading(
            &devices[i], texts[i], ARRAYSIZE(texts[i])
        );

        if (!GetTextExtentPoint32W(
            dc, texts[i], (int)wcslen(texts[i]), &textSizes[i]))
        {
            SelectObject(dc, oldFont);
            DeleteObject(font);
            DeleteDC(dc);
            return FALSE;
        }

        if (count > 0)
            width += itemGap;

        width += iconSize + textGap + textSizes[i].cx;
        count++;
    }

    int leftLimit = layout->taskButtons.right + padding;
    int rightLimit = layout->notificationArea.left - padding;
    int x = rightLimit - width;

    if (count == 0 || x < leftLimit)
    {
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteDC(dc);
        return FALSE;
    }

    BITMAPINFO bitmapInfo = {0};

    bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmapInfo.bmiHeader.biWidth = width;
    bitmapInfo.bmiHeader.biHeight = -height;
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;

    void *pixelMemory = NULL;

    HBITMAP bitmap = CreateDIBSection(
        dc, &bitmapInfo, DIB_RGB_COLORS, &pixelMemory, NULL, 0
    );

    if (bitmap == NULL || pixelMemory == NULL)
    {
        if (bitmap != NULL)
            DeleteObject(bitmap);

        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteDC(dc);
        return FALSE;
    }

    DWORD *pixels = pixelMemory;
    memset(pixels, 0, (size_t)width * height * sizeof(*pixels));

    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);

    if (oldBitmap == NULL || oldBitmap == HGDI_ERROR)
    {
        DeleteObject(bitmap);
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteDC(dc);
        return FALSE;
    }

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));

    int cursor = padding;
    int iconPositions[MAX_DEVICES] = {0};

    // GDI draws the percentages into the RGB mask first.
    for (UINT i = 0; i < MAX_DEVICES; i++)
    {
        if (!devices[i].active)
            continue;

        iconPositions[i] = cursor;

        RECT textRect = {
            cursor + iconSize + textGap,
            0,
            cursor + iconSize + textGap + textSizes[i].cx + 1,
            height
        };

        DrawTextW(
            dc,
            texts[i],
            -1,
            &textRect,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX
        );

        cursor += iconSize + textGap + textSizes[i].cx + itemGap;
    }

    // Synchronize GDI before touching the memory of the bitmap.
    GdiFlush();

    for (UINT i = 0; i < MAX_DEVICES; i++)
    {
        if (devices[i].active)
        {
            draw_pictogram(
                pixels,
                width,
                height,
                iconPositions[i],
                (height - iconSize) / 2,
                iconSize,
                get_icon_kind(devices[i].reading.kind)
            );
        }
    }

    // Convert grayscale coverage to premultiplied white ARGB pixels.
    for (size_t i = 0; i < (size_t)width * height; i++)
    {
        DWORD pixel = pixels[i];
        DWORD red = (pixel >> 16) & 0xFF;
        DWORD green = (pixel >> 8) & 0xFF;
        DWORD blue = pixel & 0xFF;

        DWORD alpha = (DWORD)max_int((int)red,
                                    max_int((int)green, (int)blue));

        pixels[i] = (alpha << 24) | (alpha << 16) |
                    (alpha << 8) | alpha;
    }

    POINT destination = {x, layout->taskbar.top};
    POINT source = {0, 0};
    SIZE size = {width, height};

    BLENDFUNCTION blend = {
        AC_SRC_OVER, 0, 255, AC_SRC_ALPHA
    };

    BOOL updated = UpdateLayeredWindow(
        trayWindow,
        NULL,
        &destination,
        &size,
        dc,
        &source,
        0,
        &blend,
        ULW_ALPHA
    );

    SelectObject(dc, oldBitmap);
    SelectObject(dc, oldFont);

    DeleteObject(bitmap);
    DeleteObject(font);
    DeleteDC(dc);

    if (updated)
    {
        SetWindowPos(
            trayWindow, HWND_TOPMOST,
            0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE |
            SWP_NOACTIVATE | SWP_SHOWWINDOW
        );
    }

    return updated;
}

/* A single conventional tray icon is available when the widget cannot fit.
   It keeps the application reachable without covering taskbar buttons. */
static void update_fallback_icon(void)
{
    NOTIFYICONDATAW icon = {0};

    icon.cbSize = sizeof(icon);
    icon.hWnd = trayWindow;
    icon.uID = FALLBACK_ICON_ID;
    icon.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    icon.uCallbackMessage = WM_TRAY_ICON;
    icon.hIcon = LoadIcon(NULL, IDI_INFORMATION);

    size_t used = 0;

    for (UINT i = 0; i < MAX_DEVICES; i++)
    {
        if (!devices[i].active)
            continue;

        WCHAR reading[8] = {0};

        format_reading(&devices[i], reading, ARRAYSIZE(reading));

        if (used < ARRAYSIZE(icon.szTip))
        {
            int written = swprintf(
                icon.szTip + used,
                ARRAYSIZE(icon.szTip) - used,
                L"%ls%ls: %ls",
                used > 0 ? L"\n" : L"",
                devices[i].reading.name, reading
            );

            if (written < 0)
            {
                icon.szTip[ARRAYSIZE(icon.szTip) - 1] = L'\0';
                break;
            }

            used += (size_t)written;
        }
    }

    if (used == 0)
        swprintf(icon.szTip, ARRAYSIZE(icon.szTip), L"Battery App");

    DWORD command = fallbackVisible ? NIM_MODIFY : NIM_ADD;

    fallbackVisible = Shell_NotifyIconW(command, &icon);

    if (!fallbackVisible && command == NIM_MODIFY)
        fallbackVisible = Shell_NotifyIconW(NIM_ADD, &icon);
}

static void remove_fallback_icon(void)
{
    if (!fallbackVisible)
        return;

    NOTIFYICONDATAW icon = {0};

    icon.cbSize = sizeof(icon);
    icon.hWnd = trayWindow;
    icon.uID = FALLBACK_ICON_ID;

    Shell_NotifyIconW(NIM_DELETE, &icon);

    fallbackVisible = FALSE;
}

static void hide_widget(BOOL refreshFallback)
{
    if (widgetVisible)
        ShowWindow(trayWindow, SW_HIDE);

    widgetVisible = FALSE;

    if (!fallbackVisible || refreshFallback)
        update_fallback_icon();
}

/* Position checks are cheap; the bitmap is regenerated only when needed. */
static void refresh_widget(BOOL force)
{
    TaskbarLayout layout;

    if (!query_taskbar_layout(&layout))
    {
        cachedLayoutValid = FALSE;
        hide_widget(force);
        return;
    }

    if (!force && cachedLayoutValid &&
        same_layout(&layout, &cachedLayout))
    {
        if (widgetVisible)
        {
            SetWindowPos(trayWindow, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return;
    }

    cachedLayout = layout;
    cachedLayoutValid = TRUE;

    if (render_widget(&layout))
    {
        widgetVisible = TRUE;
        remove_fallback_icon();
    }
    else
    {
        hide_widget(force);
    }
}

void tray_publish(const BatteryReading *reading)
{
    // The window receives an owned copy, never a pointer to a worker's stack.
    BatteryReading *copy = malloc(sizeof(*copy));

    if (copy == NULL)
        return;

    *copy = *reading;

    if (!PostMessageW(trayWindow, WM_BATTERY, 0, (LPARAM)copy))
        free(copy);
}

void tray_begin_cycle(void)
{
    PostMessageW(trayWindow, WM_SCAN_BEGIN, 0, 0);
}

void tray_end_cycle(BOOL success)
{
    PostMessageW(trayWindow, WM_SCAN_END, success, 0);
}

static void close_worker(void)
{
    if (stopEvent != NULL)
        SetEvent(stopEvent);

    if (worker != NULL)
    {
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
        worker = NULL;
    }

    // Free unread messages once the worker can no longer publish more readings.
    MSG pending;

    while (PeekMessageW(&pending, trayWindow, WM_BATTERY, WM_BATTERY, PM_REMOVE))
        free((void *)pending.lParam);
}

static void show_context_menu(HWND hwnd)
{
    HMENU menu = CreatePopupMenu();

    if (menu == NULL)
        return;

    AppendMenuW(menu, MF_STRING, EXIT_COMMAND, L"Exit Battery App");

    POINT cursor = {0};
    GetCursorPos(&cursor);

    SetForegroundWindow(hwnd);

    UINT command = TrackPopupMenu(
        menu,
        TPM_RETURNCMD | TPM_RIGHTBUTTON,
        cursor.x, cursor.y,
        0, hwnd, NULL
    );

    DestroyMenu(menu);
    PostMessageW(hwnd, WM_NULL, 0, 0);

    if (command == EXIT_COMMAND)
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

static LRESULT CALLBACK window_proc(
    HWND hwnd,
    UINT message,
    WPARAM wParam,
    LPARAM lParam)
{
    if (taskbarCreatedMessage != 0 &&
        message == taskbarCreatedMessage)
    {
        fallbackVisible = FALSE;
        cachedLayoutValid = FALSE;
        refresh_widget(TRUE);
        return 0;
    }

    switch (message)
    {
        case WM_SCAN_BEGIN:
        {
            for (UINT i = 0; i < MAX_DEVICES; i++)
                devices[i].seen = FALSE;

            return 0;
        }

        case WM_BATTERY:
        {
            BatteryReading *reading = (BatteryReading *)lParam;
            UINT slot = MAX_DEVICES;
            UINT freeSlot = MAX_DEVICES;

            for (UINT i = 0; i < MAX_DEVICES; i++)
            {
                if (wcscmp(devices[i].reading.instanceId,
                           reading->instanceId) == 0)
                {
                    slot = i;
                    break;
                }

                if (!devices[i].active && freeSlot == MAX_DEVICES)
                    freeSlot = i;
            }

            if (slot == MAX_DEVICES)
                slot = freeSlot;

            if (slot != MAX_DEVICES)
            {
                devices[slot].reading = *reading;
                devices[slot].active = TRUE;
                devices[slot].seen = TRUE;
            }

            free(reading);
            return 0;
        }

        case WM_SCAN_END:
        {
            if (wParam)
            {
                for (UINT i = 0; i < MAX_DEVICES; i++)
                {
                    if (!devices[i].seen)
                        devices[i].active = FALSE;
                }
            }

            refresh_widget(TRUE);
            return 0;
        }

        case WM_TIMER:
        {
            if (wParam == LAYOUT_TIMER)
                refresh_widget(FALSE);

            return 0;
        }

        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
        {
            cachedLayoutValid = FALSE;
            refresh_widget(TRUE);
            return 0;
        }

        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_RBUTTONUP:
            show_context_menu(hwnd);
            return 0;

        case WM_TRAY_ICON:
        {
            if (lParam == WM_RBUTTONUP)
                show_context_menu(hwnd);
            else if (lParam == WM_LBUTTONDBLCLK)
                PostMessageW(hwnd, WM_CLOSE, 0, 0);

            return 0;
        }

        case WM_CLOSE:
        {
            KillTimer(hwnd, LAYOUT_TIMER);
            close_worker();
            DestroyWindow(hwnd);
            return 0;
        }

        case WM_DESTROY:
        {
            KillTimer(hwnd, LAYOUT_TIMER);
            close_worker();
            remove_fallback_icon();
            PostQuitMessage(0);
            return 0;
        }

        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

int tray_run(void)
{
    // Match the system DPI for taskbar coordinates and the drawing surface.
    SetProcessDPIAware();

    HINSTANCE instance = GetModuleHandleW(NULL);

    taskbarCreatedMessage = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSW windowClass = {0};

    windowClass.hInstance = instance;
    windowClass.lpfnWndProc = window_proc;
    windowClass.lpszClassName = L"BatteryAppTray";

    if (!RegisterClassW(&windowClass))
        return 1;

    stopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);

    if (stopEvent == NULL)
        return 1;

    trayWindow = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW |
        WS_EX_NOACTIVATE | WS_EX_TOPMOST,
        windowClass.lpszClassName,
        L"Battery App",
        WS_POPUP,
        0, 0, 1, 1,
        NULL, NULL, instance, NULL
    );

    if (trayWindow == NULL)
    {
        CloseHandle(stopEvent);
        return 1;
    }

    if (SetTimer(trayWindow, LAYOUT_TIMER, 1000, NULL) == 0)
    {
        DestroyWindow(trayWindow);
        CloseHandle(stopEvent);
        return 1;
    }

    uintptr_t thread = _beginthreadex(
        NULL, 0, battery_monitor, stopEvent, 0, NULL
    );

    worker = (HANDLE)thread;

    if (worker == NULL)
    {
        DestroyWindow(trayWindow);
        CloseHandle(stopEvent);
        return 1;
    }

    MSG message;
    BOOL result;

    while ((result = GetMessageW(&message, NULL, 0, 0)) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    close_worker();

    if (IsWindow(trayWindow))
        DestroyWindow(trayWindow);

    CloseHandle(stopEvent);

    return result == -1 ? 1 : 0;
}


