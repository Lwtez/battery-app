# Battery App

Battery App is a lightweight native Windows 11 utility that displays the battery levels of wireless peripherals directly on the taskbar. It is written in C and uses the Win32 and HID APIs to communicate with compatible 2.4 GHz USB receivers.

[**Download Battery App for Windows (x64)**](https://github.com/Lwtez/battery-app/releases/latest/download/battery_app.exe) · [Releases](https://github.com/Lwtez/battery-app/releases)

## Features

- Compact taskbar widget with device icons and battery percentages.
- Automatic battery updates every 60 seconds.
- Automatic detection of supported USB receivers and connected devices.
- Support for multiple peripherals, including devices with identical USB vendor and product IDs.
- Fallback notification-area icon when the widget cannot fit on the taskbar.
- Portable executable with no separate runtime or vendor software required for compatible devices.

## Compatibility

**Requirements:** Windows 11 (x64) and a supported 2.4 GHz USB receiver.

| Device or protocol | Status |
| --- | --- |
| Attack Shark X3 | Tested on hardware; battery readings are reported in 10% steps |
| HS5 wireless headset | Tested on hardware |
| Attack Shark R1, X6, X11, X3 Max, V3 Pro, V6 | Experimental; protocol support implemented, awaiting hardware verification |
| Delux M900 Pro | Experimental; protocol support implemented, awaiting hardware verification |
| Standard HID battery reporting | Experimental fallback for compatible USB wireless receivers |

Device support depends on the receiver and its firmware. Bluetooth peripherals are outside the current scope. Device variants that share a USB identifier may use different protocols.

## Getting started

1. Download `battery_app.exe` from the [latest release](https://github.com/Lwtez/battery-app/releases/latest).
2. Save the executable in a folder of your choice and run it.
3. Connect or turn on your supported wireless peripherals.

Their battery levels appear beside the Windows notification area. A dash indicates that the current charge could not be read. To close the application, right-click the widget or its fallback tray icon and select **Exit Battery App**.

### Start automatically with Windows

Press `Win + R`, enter `shell:startup`, and create a shortcut to `battery_app.exe` in the folder that opens. Battery App will start when you sign in.

## Build from source

### Requirements

- A C17-compatible Windows toolchain (MinGW-w64 tested)
- CMake 4.0 or later
- Ninja

To build the current development version:

```bash
git clone --branch develop https://github.com/Lwtez/battery-app.git
cd battery-app
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The compiled executable is `build/battery_app.exe`. You can also build the project in CLion using a Release CMake profile.

## Development

| Branch | Purpose |
| --- | --- |
| `main` | Stable releases |
| `develop` | Ongoing development and experimental device support |

If you already have a clone, switch to the development branch:

```bash
git switch develop
```

Manufacturer-specific battery handlers are located in `src/protocols/`. The USB and HID enumeration logic, background battery polling, and taskbar widget are implemented in separate modules under `src/`.

### Reporting an unsupported device

If the battery level of a wireless peripheral is unavailable, [open an issue](https://github.com/Lwtez/battery-app/issues/new) and include:

- Manufacturer and exact device model.
- Whether it uses its own 2.4 GHz USB receiver.
- USB VID and PID, if available.
- Whether the manufacturer's software displays the battery level.

## Protocol references

- [USB-IF HID Usage Tables](https://usb.org/sites/default/files/hut1_2.pdf)
- [Microsoft Windows HID documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/)
- [Attack Shark battery protocol observations](https://github.com/daeoxide/attackshark-battery-windows/blob/main/docs/PROTOCOL.md)
- [Wireless Device Battery Monitor protocol notes](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor)
