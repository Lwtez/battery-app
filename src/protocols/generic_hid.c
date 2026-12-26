#include "generic_hid.h"
#include "../hid.h"
#include <stdlib.h>

// USB-IF HID Usage Tables: Generic Device Controls / Battery Strength,
// and Battery System / Relative State of Charge.
#define GENERIC_DEVICE_CONTROLS_PAGE 0x06
#define BATTERY_STRENGTH_USAGE 0x20
#define WIRELESS_CHANNEL_USAGE 0x21
#define WIRELESS_ID_USAGE 0x22
#define BATTERY_SYSTEM_PAGE 0x85
#define RELATIVE_STATE_OF_CHARGE_USAGE 0x64

typedef struct
{
    HIDP_VALUE_CAPS caps;
    USAGE usage;
} BatteryField;

BOOL has_hid_wireless_controls(PHIDP_PREPARSED_DATA preparsedData)
{
    static const HIDP_REPORT_TYPE types[] = {
        HidP_Input, HidP_Output, HidP_Feature
    };

    static const USAGE usages[] = {
        WIRELESS_CHANNEL_USAGE, WIRELESS_ID_USAGE
    };

    for (size_t t = 0; t < ARRAYSIZE(types); t++)
    {
        for (size_t u = 0; u < ARRAYSIZE(usages); u++)
        {
            HIDP_VALUE_CAPS cap = {0};
            USHORT count = 1;

            NTSTATUS status = HidP_GetSpecificValueCaps(
                types[t], GENERIC_DEVICE_CONTROLS_PAGE, 0, usages[u],
                &cap, &count, preparsedData
            );

            if ((status == HIDP_STATUS_SUCCESS && count > 0) ||
                status == HIDP_STATUS_BUFFER_TOO_SMALL)
            {
                return TRUE;
            }
        }
    }

    return FALSE;
}

static BOOL contains_usage(const HIDP_VALUE_CAPS *caps, USAGE usage)
{
    return caps->IsRange
        ? usage >= caps->Range.UsageMin && usage <= caps->Range.UsageMax
        : caps->NotRange.Usage == usage;
}

static BOOL find_battery_field(
    PHIDP_PREPARSED_DATA preparsedData,
    HIDP_REPORT_TYPE type,
    USHORT count,
    BatteryField *field)
{
    if (count == 0)
        return FALSE;

    HIDP_VALUE_CAPS *values = calloc(count, sizeof(*values));

    if (values == NULL)
        return FALSE;

    BOOL found = FALSE;

    if (HidP_GetValueCaps(type, values, &count, preparsedData) ==
        HIDP_STATUS_SUCCESS)
    {
        for (USHORT i = 0; i < count; i++)
        {
            const HIDP_VALUE_CAPS *cap = &values[i];

            // Handle scalar, unsigned, absolute values with a declared range.
            if (!cap->IsAbsolute || cap->ReportCount != 1 ||
                cap->BitSize == 0 || cap->BitSize > 32 ||
                cap->LogicalMin < 0 || cap->LogicalMax <= cap->LogicalMin)
            {
                continue;
            }

            USAGE usage = 0;

            if (cap->UsagePage == GENERIC_DEVICE_CONTROLS_PAGE &&
                contains_usage(cap, BATTERY_STRENGTH_USAGE))
            {
                usage = BATTERY_STRENGTH_USAGE;
            }
            else if (cap->UsagePage == BATTERY_SYSTEM_PAGE &&
                     contains_usage(cap, RELATIVE_STATE_OF_CHARGE_USAGE))
            {
                usage = RELATIVE_STATE_OF_CHARGE_USAGE;
            }

            if (usage != 0)
            {
                field->caps = *cap;
                field->usage = usage;
                found = TRUE;
                break;
            }
        }
    }

    free(values);
    return found;
}

static int decode_battery(
    const BatteryField *field,
    HIDP_REPORT_TYPE type,
    PHIDP_PREPARSED_DATA preparsedData,
    BYTE *report,
    ULONG length)
{
    if (length == 0 || report[0] != field->caps.ReportID)
        return -1;

    ULONG raw = 0;

    if (HidP_GetUsageValue(
            type, field->caps.UsagePage, field->caps.LinkCollection,
            field->usage, &raw, preparsedData, (PCHAR)report, length) !=
        HIDP_STATUS_SUCCESS)
    {
        return -1;
    }

    ULONG minimum = (ULONG)field->caps.LogicalMin;
    ULONG maximum = (ULONG)field->caps.LogicalMax;

    if (raw < minimum || raw > maximum)
        return -1;

    if (field->caps.UsagePage == BATTERY_SYSTEM_PAGE)
        return raw <= 100 ? (int)raw : -1;

    ULONGLONG range = (ULONGLONG)maximum - minimum;
    ULONGLONG numerator = ((ULONGLONG)raw - minimum) * 100;

    return (int)((numerator + range / 2) / range);
}

static int read_field(
    const WCHAR *path,
    PHIDP_PREPARSED_DATA preparsedData,
    const BatteryField *field,
    HIDP_REPORT_TYPE type,
    USHORT length)
{
    if (length == 0)
        return -1;

    BYTE *report = calloc(length, 1);

    if (report == NULL)
        return -1;

    HANDLE device = CreateFileW(
        path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_EXISTING,
        type == HidP_Input ? FILE_FLAG_OVERLAPPED : 0,
        NULL
    );

    int level = -1;

    if (device != INVALID_HANDLE_VALUE)
    {
        if (type == HidP_Feature)
        {
            // A standard read-only feature request advertised by the device.
            report[0] = field->caps.ReportID;

            if (HidD_GetFeature(device, report, length))
                level = decode_battery(field, type, preparsedData,
                                       report, length);
        }
        else
        {
            // Passively wait for a few reports with the existing I/O timeout.
            for (int attempt = 0; attempt < 3 && level < 0; attempt++)
            {
                DWORD received = 0;

                if (transfer_hid(device, report, length, FALSE, &received) &&
                    received == length)
                {
                    level = decode_battery(field, type, preparsedData,
                                           report, received);
                }
            }
        }

        CloseHandle(device);
    }

    free(report);
    return level;
}

BOOL read_generic_hid_battery(
    const WCHAR *path,
    PHIDP_PREPARSED_DATA preparsedData,
    const HIDP_CAPS *caps,
    int *battery)
{
    BatteryField feature = {0};
    BatteryField input = {0};

    BOOL hasFeature = find_battery_field(
        preparsedData, HidP_Feature, caps->NumberFeatureValueCaps, &feature
    );

    BOOL hasInput = find_battery_field(
        preparsedData, HidP_Input, caps->NumberInputValueCaps, &input
    );

    *battery = -1;

    if (hasFeature)
        *battery = read_field(path, preparsedData, &feature,
                              HidP_Feature, caps->FeatureReportByteLength);

    if (*battery < 0 && hasInput)
        *battery = read_field(path, preparsedData, &input,
                              HidP_Input, caps->InputReportByteLength);

    return hasFeature || hasInput;
}
