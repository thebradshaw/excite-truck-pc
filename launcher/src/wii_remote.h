// Wii Remotes for the launcher's Controls page: pairing a remote with the PC over Bluetooth (the
// games' own platform code, wiimote/), the remotes connected now, and a quick button test.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace wii_remote {

// Turns off SDL's own Wii Remote gamepad driver: the launcher reads the remote itself for the
// button test, and the game must find it free. Call before SDL_Init.
void ConfigureSdlHints();

// A Bluetooth adapter the launcher can pair with (Windows: one is present; Linux: BlueZ answers).
bool PairingSupported();
// A setup problem worth showing (no adapter, Linux driver or permissions), else empty.
std::string Notice();

// Pairing: searches for a remote in pairing mode (red SYNC button, or 1 and 2) for up to a minute,
// pairs and connects the first one it finds.
void StartPairing();
void CancelPairing();
struct PairingState {
    bool running = false;
    bool finished = false;   // ran and stopped (found one, gave up or was cancelled)
    bool succeeded = false;  // a remote was paired and connected
    bool cancelled = false;
    float seconds = 0.0f;    // how long it has been searching
    float limit = 60.0f;
    std::string status;      // the last result from the platform code
};
PairingState Pairing();
// Back to the start of the walkthrough.
void ResetPairing();

struct Remote {
    std::string name;        // "Wii Remote" or "Wii Remote Plus"
    std::string address;     // 12 hex digits, or empty
    bool usable = true;      // the game can open it (Linux: driver and permissions)
};
// The Wii Remotes connected to the PC now (checked at most twice a second).
std::vector<Remote> Connected();

// The button test: opens the first connected remote, lights its first LED, rumbles it briefly and
// reads its buttons. Poll every frame while the test is shown; Close before a game starts.
bool TestPoll();             // false while no remote could be opened
uint16_t TestButtons();      // WPAD bits: 0x0001 left, 0x0002 right, 0x0004 down, 0x0008 up,
                             // 0x0010 plus, 0x0100 two, 0x0200 one, 0x0400 B, 0x0800 A,
                             // 0x1000 minus, 0x8000 HOME
int TestBattery();           // 0..100, -1 unknown
void TestClose();

// Stops a search and lets go of the remote (the launcher is closing).
void Shutdown();

} // namespace wii_remote
