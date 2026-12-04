#include "wii_remote.h"

#include "wiimote/wiimote_platform.h"

#include <SDL3/SDL_hidapi.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

namespace wii_remote {
namespace {

constexpr unsigned short kNintendo = 0x057E;
constexpr unsigned short kRemote = 0x0306;     // RVL-CNT-01
constexpr unsigned short kRemotePlus = 0x0330; // RVL-CNT-01-TR

using Clock = std::chrono::steady_clock;

bool HidReady() {
    static const bool ready = SDL_hid_init() == 0;
    return ready;
}

// --- Pairing ------------------------------------------------------------------------------------
std::mutex g_pairMutex;
std::thread g_pairThread;
std::atomic<bool> g_pairCancel{false};
std::atomic<bool> g_pairRunning{false};
PairingState g_pair;            // under g_pairMutex
Clock::time_point g_pairStart;

void PairLoop() {
    std::string status;
    bool succeeded = false;
    while (!g_pairCancel.load()) {
        const int found = Wiimote::Platform::DiscoverAndPair(g_pairCancel, status);
        {
            std::lock_guard<std::mutex> lock(g_pairMutex);
            if (!status.empty()) g_pair.status = status;
        }
        if (found > 0) {
            succeeded = true;
            break;
        }
        if (Clock::now() - g_pairStart > std::chrono::seconds(60)) break;
    }
    std::lock_guard<std::mutex> lock(g_pairMutex);
    g_pair.running = false;
    g_pair.finished = true;
    g_pair.succeeded = succeeded;
    g_pair.cancelled = g_pairCancel.load() && !succeeded;
    g_pairRunning = false;
}

// --- Connected remotes --------------------------------------------------------------------------
std::mutex g_listMutex;
std::vector<Remote> g_list;
Clock::time_point g_listChecked{};

bool IsRemote(const SDL_hid_device_info* d) {
    return d->vendor_id == kNintendo && (d->product_id == kRemote || d->product_id == kRemotePlus);
}

// --- Button test --------------------------------------------------------------------------------
SDL_hid_device* g_test = nullptr;
std::string g_testPath;
uint16_t g_buttons = 0;
int g_battery = -1;
Clock::time_point g_testOpened{};
Clock::time_point g_testRetry{};
bool g_rumbleOn = false;

bool Send(std::initializer_list<uint8_t> bytes) {
    uint8_t report[22] = {};
    size_t n = 0;
    for (uint8_t b : bytes) report[n++] = b;
    if (n >= 2 && g_rumbleOn) report[1] |= 0x01;
    return SDL_hid_write(g_test, report, n) >= 0;
}

void OpenTest() {
    if (!HidReady()) return;
    SDL_hid_device_info* devices = SDL_hid_enumerate(kNintendo, 0);
    for (SDL_hid_device_info* d = devices; d != nullptr && g_test == nullptr; d = d->next) {
        if (!IsRemote(d) || d->path == nullptr || !Wiimote::Platform::Usable(*d)) continue;
        const std::string address = Wiimote::Platform::AddressFor(*d);
        if (!address.empty() && !Wiimote::Platform::MaybeConnected(address)) continue;
        g_test = SDL_hid_open_path(d->path);
        if (g_test != nullptr) g_testPath = d->path;
    }
    SDL_hid_free_enumeration(devices);
    if (g_test == nullptr) return;
    g_buttons = 0;
    g_battery = -1;
    g_rumbleOn = true;
    g_testOpened = Clock::now();
    // Player 1's light, a short rumble, buttons only (report 0x30), then the battery.
    if (!Send({0x11, 0x10}) || !Send({0x12, 0x00, 0x30}) || !Send({0x15, 0x00})) {
        TestClose();
    }
}

} // namespace

void ConfigureSdlHints() {
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_WII, "0");
}

bool PairingSupported() {
    return Wiimote::Platform::Query().pairing;
}

std::string Notice() {
    return Wiimote::Platform::Notice();
}

void StartPairing() {
    if (g_pairRunning.load()) return;
    if (g_pairThread.joinable()) g_pairThread.join();
    TestClose();   // the remote may be re-paired: let go of it
    g_pairCancel = false;
    g_pairRunning = true;
    {
        std::lock_guard<std::mutex> lock(g_pairMutex);
        g_pair = PairingState{};
        g_pair.running = true;
        g_pairStart = Clock::now();
    }
    g_pairThread = std::thread(PairLoop);
}

void CancelPairing() {
    g_pairCancel = true;
}

PairingState Pairing() {
    std::lock_guard<std::mutex> lock(g_pairMutex);
    PairingState state = g_pair;
    if (state.running) {
        state.seconds = std::chrono::duration<float>(Clock::now() - g_pairStart).count();
    }
    return state;
}

void ResetPairing() {
    if (g_pairRunning.load()) return;
    if (g_pairThread.joinable()) g_pairThread.join();
    std::lock_guard<std::mutex> lock(g_pairMutex);
    g_pair = PairingState{};
}

std::vector<Remote> Connected() {
    std::lock_guard<std::mutex> lock(g_listMutex);
    const auto now = Clock::now();
    if (g_listChecked != Clock::time_point{} && now - g_listChecked < std::chrono::milliseconds(500)) return g_list;
    g_listChecked = now;
    g_list.clear();
    if (!HidReady()) return g_list;
    SDL_hid_device_info* devices = SDL_hid_enumerate(kNintendo, 0);
    for (SDL_hid_device_info* d = devices; d != nullptr; d = d->next) {
        if (!IsRemote(d)) continue;
        Remote remote;
        remote.address = Wiimote::Platform::AddressFor(*d);
        if (!remote.address.empty() && !Wiimote::Platform::MaybeConnected(remote.address)) continue;
        if (std::any_of(g_list.begin(), g_list.end(),
                        [&](const Remote& r) { return !r.address.empty() && r.address == remote.address; })) {
            continue;
        }
        remote.name = d->product_id == kRemotePlus ? "Wii Remote Plus" : "Wii Remote";
        remote.usable = Wiimote::Platform::Usable(*d);
        g_list.push_back(remote);
    }
    SDL_hid_free_enumeration(devices);
    return g_list;
}

bool TestPoll() {
    const auto now = Clock::now();
    if (g_test == nullptr) {
        if (now < g_testRetry) return false;
        g_testRetry = now + std::chrono::seconds(1);
        OpenTest();
        if (g_test == nullptr) return false;
    }
    if (g_rumbleOn && now - g_testOpened > std::chrono::milliseconds(300)) {
        g_rumbleOn = false;
        Send({0x10, 0x00});
    }
    uint8_t buf[32];
    for (int i = 0; i < 64; ++i) {
        const int n = SDL_hid_read_timeout(g_test, buf, sizeof buf, 0);
        if (n < 0) {   // gone (switched off, or out of range)
            TestClose();
            return false;
        }
        if (n == 0) break;
        const uint8_t id = buf[0];
        if (id >= 0x20 && id <= 0x3F && n >= 3) {
            g_buttons = uint16_t(buf[1] & 0x1F) | uint16_t((buf[2] & 0x9F) << 8);
        }
        if (id == 0x20 && n >= 7) {
            // The status report: battery, and it ends continuous reporting, so ask again.
            g_battery = std::min(100, buf[6] * 100 / 0xC8);
            Send({0x12, 0x00, 0x30});
        }
    }
    return true;
}

uint16_t TestButtons() { return g_test != nullptr ? g_buttons : 0; }

int TestBattery() { return g_test != nullptr ? g_battery : -1; }

void TestClose() {
    if (g_test == nullptr) return;
    g_rumbleOn = false;
    Send({0x10, 0x00});
    SDL_hid_close(g_test);
    g_test = nullptr;
    g_testPath.clear();
    g_buttons = 0;
    g_battery = -1;
}

void Shutdown() {
    g_pairCancel = true;
    if (g_pairThread.joinable()) g_pairThread.join();
    TestClose();
}

} // namespace wii_remote
