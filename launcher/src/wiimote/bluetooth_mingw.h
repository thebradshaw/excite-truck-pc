// mingw-w64's bluetoothapis.h leaves out two things Windows' own header has, which the copied
// WiiCompiled pairing code (wiimote_platform_windows.cpp) uses. libbthprops.a exports both.
// Force-included into that file on MinGW builds (see CMakeLists.txt).
#pragma once

#include <windows.h>
#include <bluetoothapis.h>

#ifndef BLUETOOTH_SERVICE_ENABLE
#define BLUETOOTH_SERVICE_DISABLE 0x00
#define BLUETOOTH_SERVICE_ENABLE 0x01
#endif

extern "C" DWORD WINAPI BluetoothAuthenticateDevice(HWND hwndParent, HANDLE hRadio,
                                                    BLUETOOTH_DEVICE_INFO* pbtbi, PWSTR pszPasskey,
                                                    ULONG ulPasskeyLength);
