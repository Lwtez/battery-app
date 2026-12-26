#include <windows.h>
#include "tray.h"

int WINAPI WinMain(
    HINSTANCE instance,
    HINSTANCE previousInstance,
    LPSTR commandLine,
    int showCommand)
{
    return tray_run();
}