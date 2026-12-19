// Excite Truck (REXE01) side of Network Play. Copied into the runtime as runtime/src/netplay/ by
// the build scripts, next to netplay_runtime.cpp. Everything here is idle unless the launcher
// started the game for Network Play (NetplayRuntime::Active()).
//
// Game facts used here (all REXE01, r13 = 0x80560900):
// - Excite Race runs each main race through 0x8027E024(buf, contest id, extra) -> 0x8023B9EC(eve,
//   contest index, buf, extra, 0); -direct_to_track races come through 0x8023BEB8. Both are
//   reimplemented below to see each race start and end. A race is known by its contest id.
// - Race director ("deity"): state r13-0x2258 (1 = before the green light), countdown clock
//   r13-0x2254 (float, world time of the green light; the world clock is r13-0x2538). A Network
//   Play race is frozen before its intro until the room is ready (FreezeRace, in the simulation
//   step 0x8017952C, with the world's pause flag r13-0x2543); as a fallback the green light is
//   also kept a second ahead of the world clock.
// - Racers: table r13-0x227C (0x80 bytes each, count r13-0x2288); entry +0x5C -> the racer's
//   simulation object (vtable 0x80333C48 for CPUs), whose +0x26C is the car's scene object + 0x540. Racer 0
//   is the player. Entry +0x08 = place, +0x74 = progress along the course (what places sort by).
// - Simulation object: the car as the race sees it (places, map, collisions, CPU driving): three
//   transforms, each a 3x3 rotation then a position, at +0x3C/+0x60, +0x70/+0x94 and +0xA0/+0xC4,
//   velocity at +0x118. Updated every world tick, even for cars far away.
// - Car scene object (what is drawn): rotation 3x3 at +0x04, position at +0x28 (a copy of both at
//   +0x4A0), four wheel positions at +0x2BBC/+0x2C7C/+0x2D3C/+0x2DFC. Follows the simulation
//   object, but only while the car is near the camera.
// - Other players' trucks are puppets: their CPU racers are put where the other PC says after every
//   world tick (simulation object) and again before drawing (scene object), so the race's places,
//   map and collisions see the real players, and the local CPU driving never shows.
// - Race render 0x8000B2AC (called once a frame by the race loop after the simulation step):
//   reimplemented so that other players' trucks are posed after physics and before drawing.
// - Stars: score manager *(r13-0x2698); per-car entries at +0x9E4, 0xC0 apart, count at +0xFE4;
//   entry +0x04 = 1 for the player, +0x14 and +0x18 = stars (float).
// - Rank targets: *(r13-0x2644) holds the race's star thresholds S, A, B, C, D (int) and the
//   passing grade at +0x14. Network Play multiplies the thresholds by the players in the race.
// - Results: Awards object *(0x8055E884): +0x2A8 place (0 until pushed), +0x2B8 race time.

#include "netplay_runtime.h"

#include "abi_bridge.h"
#include "hle_stubs.h"
#include "ppc_runtime.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace et_netplay_detail {

constexpr uint32_t kR13 = 0x80560900u;
constexpr uint32_t kDeityState = kR13 - 0x2258;
constexpr uint32_t kDeityClock = kR13 - 0x2254;   // world time of the green flag
constexpr uint32_t kWorldTime = kR13 - 0x2538;
constexpr uint32_t kWorldPaused = kR13 - 0x2543;   // u8, 1 = the world tick only draws (pause)
constexpr uint32_t kRacerTable = kR13 - 0x227C;
constexpr uint32_t kRacerCount = kR13 - 0x2288;
constexpr uint32_t kScoreManager = kR13 - 0x2698;
constexpr uint32_t kGradeSchedule = kR13 - 0x2644;
constexpr uint32_t kAwardsPointer = 0x8055E884u;

constexpr uint32_t kWheelOffsets[4] = {0x2BBC, 0x2C7C, 0x2D3C, 0x2DFC};

bool IsGuestPointer(uint32_t p) { return p >= 0x80000000u && p < 0x817FF000u && (p & 3) == 0; }
uint32_t R32(uint32_t a) { return Memory::Read32(a); }
float RF(uint32_t a) { return Memory::ReadFloat32(a); }
void WF(uint32_t a, float v) { Memory::WriteFloat32(a, v); }

uint32_t Call(CpuContext* ctx, uint32_t fn) {
    InvokeIndirectCpu(fn, ctx);
    return ctx->gpr[3];
}

// Testing: WC_NET_DUMP_RESULT=1 prints a race's result buffer when the race returns.
void DumpResult(const char* what, uint32_t buf, uint32_t size) {
    static const bool on = std::getenv("WC_NET_DUMP_RESULT") != nullptr;
    if (!on || !IsGuestPointer(buf)) return;
    std::fprintf(stderr, "[netplay] %s result at %08X:", what, buf);
    for (uint32_t i = 0; i < size; i += 4) std::fprintf(stderr, "%s%08X", i % 32 ? " " : "\n  ", Memory::Read32(buf + i));
    std::fprintf(stderr, "\n");
}

std::string ReadString(uint32_t addr, size_t max = 32) {
    std::string s;
    for (size_t i = 0; i < max; ++i) {
        const char c = char(Memory::Read8(addr + uint32_t(i)));
        if (!c) break;
        s += c;
    }
    return s;
}

double NowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// ---- Race identity -----------------------------------------------------------------------------

struct Pick {
    uint32_t contestId = 0;   // the contest's id (contest +0), the same on every copy of the disc
    int32_t eve = -1, contest = 0;
};

std::string KeyOf(const Pick& p) { return "et/" + std::to_string(p.contestId); }

std::string TitleOf(CpuContext* ctx, const Pick& p) {
    std::string name;
    if (ctx && p.eve >= 0) {
        const uint32_t saved3 = ctx->gpr[3];
        ctx->gpr[3] = uint32_t(p.eve);
        const uint32_t eve = Call(ctx, 0x80012820u);
        ctx->gpr[3] = saved3;
        if (IsGuestPointer(eve)) name = ReadString(eve + 8);
    }
    if (name.empty()) name = "Race";
    for (auto& c : name) if (c == '_') c = ' ';
    name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
    return name + " " + std::to_string(p.contest + 1);
}

// ---- State --------------------------------------------------------------------------------------

struct Pose {
    float m[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    float p[3] = {};
};

struct Ghost {
    bool has = false;
    float lastTime = -1;
    double receivedAt = 0;
    netplay::VehicleState state;
};

struct EtState {
    bool inRace = false;         // between race start and race end
    uint32_t truck = 0, paint = 0;
    // Start-line hold, and the freeze before the intro (FreezeRace).
    bool holding = false;
    bool released = false;
    double frozenSince = 0;
    bool pausedByUs = false;
    // Stars.
    float countedScore = 0;
    bool scoreInit = false;
    // Start grid, as loaded (racer i's spot).
    bool gridCaptured = false;
    std::array<Pose, netplay::kRaceSlots> grid{};
    // Rank targets.
    uint32_t scaledObject = 0;
    int scaleFactor = 1;         // players in the race when the targets were scaled
    int32_t originalThresholds[5] = {};
    // Finish.
    bool finishSent = false;
    // States.
    std::array<Ghost, netplay::kRaceSlots> ghosts{};
    int mySlot = 0;
    // A race picked before the room was joined (a -direct_to_track start) is shared once it is.
    bool announcePending = false;
    std::string announceKey, announceTitle;
    double announceSince = 0;
} g_et;

uint32_t RacerScene(int racer) {
    const uint32_t table = R32(kRacerTable);
    const int count = int(R32(kRacerCount));
    if (!IsGuestPointer(table) || racer < 0 || racer >= count || count > 8) return 0;
    const uint32_t obj = R32(table + uint32_t(racer) * 0x80 + 0x5C);
    if (!IsGuestPointer(obj)) return 0;
    const uint32_t link = R32(obj + 0x26C);
    if (!IsGuestPointer(link)) return 0;
    const uint32_t scene = link - 0x540;
    return R32(scene) == 0x8033A300u ? scene : 0;   // car scene object vtable
}

// A racer's simulation object (see the top of the file), or 0.
uint32_t RacerSim(int racer) {
    const uint32_t table = R32(kRacerTable);
    const int count = int(R32(kRacerCount));
    if (!IsGuestPointer(table) || racer < 0 || racer >= count || count > 8) return 0;
    const uint32_t obj = R32(table + uint32_t(racer) * 0x80 + 0x5C);
    if (!IsGuestPointer(obj) || !IsGuestPointer(R32(obj + 0x26C))) return 0;
    return R32(R32(obj + 0x26C) - 0x540) == 0x8033A300u ? obj : 0;   // it links to a car scene object
}

// Racer on this PC for a race slot: my slot is racer 0, the other slots fill racers 1..5 in order.
int RacerForSlot(int slot) {
    if (slot == g_et.mySlot) return 0;
    return slot < g_et.mySlot ? slot + 1 : slot;
}

Pose ReadPose(uint32_t scene) {
    Pose p;
    for (int i = 0; i < 9; ++i) p.m[i] = RF(scene + 0x04 + 4 * i);
    for (int i = 0; i < 3; ++i) p.p[i] = RF(scene + 0x28 + 4 * i);
    return p;
}

void MatrixToQuat(const float* m, float* q) {
    const float tr = m[0] + m[4] + m[8];
    if (tr > 0) {
        const float s = std::sqrt(tr + 1.0f) * 2;
        q[3] = 0.25f * s; q[0] = (m[7] - m[5]) / s; q[1] = (m[2] - m[6]) / s; q[2] = (m[3] - m[1]) / s;
    } else if (m[0] > m[4] && m[0] > m[8]) {
        const float s = std::sqrt(1.0f + m[0] - m[4] - m[8]) * 2;
        q[3] = (m[7] - m[5]) / s; q[0] = 0.25f * s; q[1] = (m[1] + m[3]) / s; q[2] = (m[2] + m[6]) / s;
    } else if (m[4] > m[8]) {
        const float s = std::sqrt(1.0f + m[4] - m[0] - m[8]) * 2;
        q[3] = (m[2] - m[6]) / s; q[0] = (m[1] + m[3]) / s; q[1] = 0.25f * s; q[2] = (m[5] + m[7]) / s;
    } else {
        const float s = std::sqrt(1.0f + m[8] - m[0] - m[4]) * 2;
        q[3] = (m[3] - m[1]) / s; q[0] = (m[2] + m[6]) / s; q[1] = (m[5] + m[7]) / s; q[2] = 0.25f * s;
    }
}

void QuatToMatrix(const float* qin, float* m) {
    float q[4] = {qin[0], qin[1], qin[2], qin[3]};
    const float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (n < 1e-6f) { const float id[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; std::memcpy(m, id, sizeof id); return; }
    for (auto& v : q) v /= n;
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = 1 - 2 * (y * y + z * z); m[1] = 2 * (x * y - z * w);     m[2] = 2 * (x * z + y * w);
    m[3] = 2 * (x * y + z * w);     m[4] = 1 - 2 * (x * x + z * z); m[5] = 2 * (y * z - x * w);
    m[6] = 2 * (x * z - y * w);     m[7] = 2 * (y * z + x * w);     m[8] = 1 - 2 * (x * x + y * y);
}

// Moves a car: body pose, and the wheels with it (w' = Rt * Rl^T * (w - pl) + pt).
void WritePose(uint32_t scene, const Pose& target) {
    const Pose local = ReadPose(scene);
    for (uint32_t off : kWheelOffsets) {
        float d[3], r[3], o[3];
        for (int i = 0; i < 3; ++i) d[i] = RF(scene + off + 4 * i) - local.p[i];
        for (int i = 0; i < 3; ++i) r[i] = local.m[0 + i] * d[0] + local.m[3 + i] * d[1] + local.m[6 + i] * d[2];
        for (int i = 0; i < 3; ++i) o[i] = target.m[3 * i] * r[0] + target.m[3 * i + 1] * r[1] + target.m[3 * i + 2] * r[2];
        for (int i = 0; i < 3; ++i) WF(scene + off + 4 * i, o[i] + target.p[i]);
    }
    for (uint32_t base : {0x04u, 0x4A0u}) {
        for (int i = 0; i < 9; ++i) WF(scene + base + 4 * i, target.m[i]);
        for (int i = 0; i < 3; ++i) WF(scene + base + 0x24 + 4 * i, target.p[i]);
    }
}

constexpr uint32_t kSimTransforms[3][2] = {{0x3C, 0x60}, {0x70, 0x94}, {0xA0, 0xC4}};
constexpr uint32_t kSimVelocity = 0x118;

Pose ReadSimPose(uint32_t sim) {
    Pose p;
    for (int i = 0; i < 9; ++i) p.m[i] = RF(sim + 0x3C + 4 * i);
    for (int i = 0; i < 3; ++i) p.p[i] = RF(sim + 0x60 + 4 * i);
    return p;
}

// Puts a racer's simulation object at a pose, moving at vel (units per second).
void WriteSimPose(uint32_t sim, const Pose& target, const float* vel) {
    for (const auto& t : kSimTransforms) {
        for (int i = 0; i < 9; ++i) WF(sim + t[0] + 4 * i, target.m[i]);
        for (int i = 0; i < 3; ++i) WF(sim + t[1] + 4 * i, target.p[i]);
    }
    for (int i = 0; i < 3; ++i) WF(sim + kSimVelocity + 4 * i, vel ? vel[i] : 0.0f);
}

// The four wheels, in the truck's frame (for the others to draw the suspension as it is).
void ReadWheels(uint32_t scene, netplay::VehicleState& st) {
    const Pose b = ReadPose(scene);
    st.parts = 4;
    for (int k = 0; k < 4; ++k) {
        float d[3];
        for (int i = 0; i < 3; ++i) d[i] = RF(scene + kWheelOffsets[k] + 4 * i) - b.p[i];
        for (int i = 0; i < 3; ++i) st.part[k][i] = b.m[0 + i] * d[0] + b.m[3 + i] * d[1] + b.m[6 + i] * d[2];
        st.part[k][3] = st.part[k][4] = st.part[k][5] = 0;
        st.part[k][6] = 1;
    }
}

// Puts the wheels where the sender has them, around a truck already at pose t.
void WriteWheels(uint32_t scene, const Pose& t, const netplay::VehicleState& st) {
    if (st.parts < 4) return;
    for (int k = 0; k < 4; ++k) {
        const float* r = st.part[k];
        for (int i = 0; i < 3; ++i) {
            WF(scene + kWheelOffsets[k] + 4 * i, t.m[3 * i] * r[0] + t.m[3 * i + 1] * r[1] + t.m[3 * i + 2] * r[2] + t.p[i]);
        }
    }
}

// Name tags: the race camera keeps its axes at 0x804BE0B0 (three rows: screen x, up, forward) and
// its position at 0x804BE0D4. The race projection's vertical focal length is about 1.6.
constexpr uint32_t kCameraPos = 0x804BE0D4u;

float TagFocal() {
    static const float f = [] {
        const char* e = std::getenv("WC_NET_TAG_FOCAL");
        return e && *e ? float(std::atof(e)) : 1.6f;
    }();
    return f;
}

void UpdateTag(int slot, const float* pos, bool show) {
    if (!show) {
        NetplayRuntime::SetNameTag(uint8_t(slot), 0, 0, 1, false);
        return;
    }
    float axes[9], cam[3], d[3];
    for (int i = 0; i < 9; ++i) axes[i] = RF(kCameraPos - 0x24 + 4 * i);
    for (int i = 0; i < 3; ++i) cam[i] = RF(kCameraPos + 4 * i);
    for (int i = 0; i < 3; ++i) d[i] = pos[i] - cam[i];
    d[1] += 2.5f;   // above the truck
    const float x = axes[0] * d[0] + axes[1] * d[1] + axes[2] * d[2];
    const float y = axes[3] * d[0] + axes[4] * d[1] + axes[5] * d[2];
    const float depth = axes[6] * d[0] + axes[7] * d[1] + axes[8] * d[2];
    const bool visible = depth > 2.0f && depth < 400.0f;
    NetplayRuntime::SetNameTag(uint8_t(slot), visible ? x / depth : 0, visible ? y / depth : 0, TagFocal(), visible);
}

// Where another player's truck (or a CPU run on the starter's PC) is now: its last state moved on
// by its velocity for the time since it arrived (at most a quarter second).
bool GhostTarget(int slot, double now, Pose& target, float* vel) {
    const Ghost& gh = g_et.ghosts[slot];
    if (!gh.has) return false;
    const float ahead = float(std::clamp(now - gh.receivedAt, 0.0, 0.25));
    QuatToMatrix(gh.state.rot, target.m);
    for (int i = 0; i < 3; ++i) {
        target.p[i] = gh.state.pos[i] + gh.state.vel[i] * ahead;
        vel[i] = gh.state.vel[i];
    }
    return true;
}

// After every world tick: the puppets' simulation objects go where the other PCs say, so places,
// the map and collisions use the real players and the local CPU driving is undone. A joiner's
// own truck starts on its slot's grid spot (on every PC the player is racer 0, on the pole).
void PoseGhostsForSim() {
    if (!g_et.inRace || !NetplayRuntime::Active()) return;
    if (g_et.gridCaptured && g_et.mySlot > 0 && g_et.mySlot < netplay::kRaceSlots && R32(kDeityState) == 1) {
        if (const uint32_t me = RacerSim(0)) WriteSimPose(me, g_et.grid[g_et.mySlot], nullptr);
    }
    const double now = NowSeconds();
    for (int slot = 0; slot < netplay::kRaceSlots; ++slot) {
        Pose target;
        float vel[3];
        if (!GhostTarget(slot, now, target, vel)) continue;
        if (const uint32_t sim = RacerSim(RacerForSlot(slot))) WriteSimPose(sim, target, vel);
    }
}

// Before drawing: the same poses on the scene objects (the drawn trucks and their wheels), which
// otherwise follow the simulation only near the camera, and the name tags.
void ApplyGhosts() {
    if (!g_et.inRace) return;
    if (g_et.gridCaptured && g_et.mySlot > 0 && g_et.mySlot < netplay::kRaceSlots && R32(kDeityState) == 1) {
        if (const uint32_t me = RacerScene(0)) WritePose(me, g_et.grid[g_et.mySlot]);
    }
    const double now = NowSeconds();
    for (int slot = 0; slot < netplay::kRaceSlots; ++slot) {
        Pose target;
        float vel[3];
        const uint32_t scene = GhostTarget(slot, now, target, vel) ? RacerScene(RacerForSlot(slot)) : 0;
        if (!scene) {
            UpdateTag(slot, nullptr, false);
            continue;
        }
        WritePose(scene, target);
        WriteWheels(scene, target, g_et.ghosts[slot].state);
        UpdateTag(slot, target.p, true);
    }
}

uint32_t ScoreEntry(bool player, int index = 0) {
    const uint32_t mgr = R32(kScoreManager);
    if (!IsGuestPointer(mgr)) return 0;
    const int count = int(R32(mgr + 0xFE4));
    if (count <= 0 || count > 8) return 0;
    for (int i = 0; i < count; ++i) {
        const uint32_t e = mgr + 0x9E4 + uint32_t(i) * 0xC0;
        if (player ? R32(e + 4) == 1 : i == index) return e;
    }
    return 0;
}

void RestoreThresholds() {
    if (g_et.scaledObject && R32(kGradeSchedule) == g_et.scaledObject) {
        for (int i = 0; i < 5; ++i) Memory::Write32(g_et.scaledObject + 4 * i, uint32_t(g_et.originalThresholds[i]));
    }
    g_et.scaledObject = 0;
}

// My race is over: the shared stars go back to one player's share (stars / players, the targets
// back to normal), so the results and the save see a single-player race.
void ScaleBackForSave() {
    const int n = g_et.scaleFactor;
    if (n > 1) {
        if (const uint32_t e = ScoreEntry(true)) {
            const float total = RF(e + 0x14);
            const float share = std::round(total / float(n));
            WF(e + 0x14, share);
            WF(e + 0x18, share);
            std::fprintf(stderr, "[netplay] race over: %.0f shared stars -> %.0f for this save (%d players)\n", total, share, n);
        }
    }
    RestoreThresholds();
    g_et.scaleFactor = 1;
}

void ResetRaceState() {
    RestoreThresholds();
    g_et.holding = false;
    g_et.released = false;
    g_et.frozenSince = 0;
    g_et.pausedByUs = false;
    g_et.scoreInit = false;
    g_et.finishSent = false;
    g_et.scaleFactor = 1;
    g_et.ghosts = {};
    g_et.gridCaptured = false;
}

// ---- Bridge -------------------------------------------------------------------------------------

struct EtBridge final : NetplayRuntime::Bridge {
    bool CanJoinNow() override { return !g_et.inRace; }
    bool CupUnlocked(const std::string&) override {
        // The course menu only offers what the save has unlocked; joining an invite skips it,
        // so the save check belongs here. Until the save's unlock table is mapped, allow it.
        return true;
    }
    // Joining is done by picking the same race in Excite Race while the invite is open.
    bool JoinsByView() override { return false; }
    void BeginRace(const std::string&) override {}
    void CurrentVehicle(uint32_t& vehicle, uint32_t& variant) override {
        vehicle = g_et.truck;
        variant = g_et.paint;
    }
    void RaceFrame(netplay::Session& s) override {
        if (!g_et.inRace) return;
        const netplay::RaceView& race = s.Race();
        for (const auto& m : race.members) if (m.member == s.MyId()) g_et.mySlot = m.slot;
        if (!g_et.gridCaptured && R32(kDeityState) == 1) {
            bool all = true;
            for (int r = 0; r < netplay::kRaceSlots && all; ++r) {
                const uint32_t sim = RacerSim(r);
                all = sim != 0;
                if (sim) g_et.grid[r] = ReadSimPose(sim);
            }
            g_et.gridCaptured = all;
        }

        // Rank targets x players, once the field is final.
        if (race.phase >= netplay::RaceView::AtLine && !g_et.scaledObject && race.Players() > 1) {
            const uint32_t obj = R32(kGradeSchedule);
            if (IsGuestPointer(obj)) {
                for (int i = 0; i < 5; ++i) {
                    const int32_t v = int32_t(R32(obj + 4 * i));
                    g_et.originalThresholds[i] = v;
                    if (v > 0) Memory::Write32(obj + 4 * i, uint32_t(netplay::ScaleRequirement(v, race.Players())));
                }
                g_et.scaledObject = obj;
                g_et.scaleFactor = race.Players();
            }
        }

        // My stars go to the others; theirs are added to my count and shown (until my race is over).
        if (const uint32_t e = g_et.finishSent ? 0 : ScoreEntry(true)) {
            const float score = RF(e + 0x14);
            if (!g_et.scoreInit || score + 0.5f < g_et.countedScore) {
                g_et.countedScore = score;   // race (re)started
                g_et.scoreInit = true;
            }
            const int earned = int(score - g_et.countedScore);
            if (earned >= 1 && race.phase >= netplay::RaceView::Racing) {
                s.EarnedStars(earned, 0, "");
                g_et.countedScore += float(earned);
            }
            netplay::StarEvent ev;
            while (s.PollStars(ev)) {
                if (ev.amount <= 0 || ev.member == s.MyId()) continue;
                WF(e + 0x14, RF(e + 0x14) + float(ev.amount));
                WF(e + 0x18, RF(e + 0x18) + float(ev.amount));
                g_et.countedScore += float(ev.amount);
                NetplayRuntime::ShowToast("+" + std::to_string(ev.amount) + (ev.amount == 1 ? " star  " : " stars  ") + ev.name,
                                          s.ColorOf(ev.member));
            }
        }

        // Finish: the results push my place.
        if (!g_et.finishSent && race.phase == netplay::RaceView::Racing) {
            const uint32_t awards = R32(kAwardsPointer);
            if (IsGuestPointer(awards)) {
                const uint32_t place = R32(awards + 0x2A8);
                if (place >= 1 && place <= 6) {
                    s.Finished(uint8_t(place), RF(awards + 0x2B8));
                    g_et.finishSent = true;
                    ScaleBackForSave();
                }
            }
        }

        // Vehicle states: mine, plus the CPUs when I started the race.
        if (race.phase >= netplay::RaceView::AtLine) {
            std::vector<netplay::VehicleState> out;
            const double now = NowSeconds();
            for (int slot = 0; slot < netplay::kRaceSlots; ++slot) {
                const bool mine = s.SlotIsMine(uint8_t(slot));
                bool cpu = s.RunsCpus();
                for (const auto& m : race.members) cpu &= m.slot != slot;
                if (!mine && !cpu) continue;
                const uint32_t sim = RacerSim(RacerForSlot(slot));
                if (!sim) continue;
                const Pose p = ReadSimPose(sim);
                netplay::VehicleState st;
                st.slot = uint8_t(slot);
                st.time = float(now);
                std::memcpy(st.pos, p.p, sizeof st.pos);
                MatrixToQuat(p.m, st.rot);
                for (int i = 0; i < 3; ++i) st.vel[i] = RF(sim + kSimVelocity + 4 * i);
                if (const uint32_t scene = RacerScene(RacerForSlot(slot))) ReadWheels(scene, st);
                out.push_back(st);
            }
            s.SendStates(out);   // sends at 20 Hz, drops the calls in between
            static const bool debug = std::getenv("WC_NET_DEBUG") != nullptr;
            static double lastLog = 0;
            if (debug && now - lastLog > 2.0) {
                lastLog = now;
                for (int r = 0; r < 6; ++r) {
                    if (const uint32_t sim = RacerSim(r)) {
                        const Pose p = ReadSimPose(sim);
                        const uint32_t entry = R32(kRacerTable) + uint32_t(r) * 0x80;
                        std::fprintf(stderr, "[netplay] racer %d at %.1f %.1f %.1f, place %u, progress %u\n", r, p.p[0], p.p[1],
                                     p.p[2], R32(entry + 0x08), R32(entry + 0x74));
                    }
                }
                for (int slot = 0; slot < 6; ++slot) {
                    if (g_et.ghosts[slot].has) {
                        const auto& st = g_et.ghosts[slot].state;
                        std::fprintf(stderr, "[netplay] ghost slot %d -> racer %d at %.1f %.1f %.1f\n", slot, RacerForSlot(slot), st.pos[0], st.pos[1], st.pos[2]);
                    }
                }
            }
            for (int slot = 0; slot < netplay::kRaceSlots; ++slot) {
                Ghost& gh = g_et.ghosts[slot];
                const auto& remote = s.Remote(uint8_t(slot));
                if (!s.SlotIsRemote(uint8_t(slot)) || !remote) { gh.has = false; continue; }
                if (!gh.has || remote->time != gh.lastTime) {
                    gh.state = *remote;
                    gh.lastTime = remote->time;
                    gh.receivedAt = now;
                    gh.has = true;
                }
            }
        }
    }
};

EtBridge g_bridge;

bool Registered() {
    static const bool done = [] {
        NetplayRuntime::Register(&g_bridge);
        return true;
    }();
    return done;
}

bool InRoom() {
    netplay::Session* s = NetplayRuntime::Session();
    return s && s->GetStatus() == netplay::Session::Status::InRoom;
}

void AnnounceIfReady() {
    if (!g_et.announcePending || !InRoom()) return;
    g_et.announcePending = false;
    NetplayRuntime::LocalRaceChosen(g_et.announceKey, g_et.announceTitle, "");
}

void RaceStarting(CpuContext* ctx, const Pick& pick) {
    if (!NetplayRuntime::Active()) return;
    Registered();
    ResetRaceState();
    g_et.inRace = true;
    g_et.announceKey = KeyOf(pick);
    g_et.announceTitle = TitleOf(ctx, pick);
    g_et.announcePending = true;
    g_et.announceSince = NowSeconds();
    std::fprintf(stderr, "[netplay] race start %s (%s)\n", g_et.announceKey.c_str(), g_et.announceTitle.c_str());
    AnnounceIfReady();
}

void RaceEnded() {
    if (!g_et.inRace) return;
    g_et.inRace = false;
    g_et.announcePending = false;
    ResetRaceState();
    NetplayRuntime::LocalRaceEnded();
}

// Network Play: until the join window has closed and everyone in the race has loaded, the race
// stays frozen on its first frame, before the intro. Then every player gets the whole intro and
// countdown at their normal length. Asked by the simulation step below; once released, a race
// never freezes again. WC_NET_TEST_HOLD=<seconds> also freezes that long.
bool FreezeRace() {
    if (!g_et.inRace || g_et.released || !NetplayRuntime::Active()) return false;
    // Only once the race director is set up and the race has run its first tick.
    if (R32(kDeityState) != 1 || !IsGuestPointer(R32(kRacerTable)) || int32_t(R32(kRacerCount)) <= 0 ||
        RF(kWorldTime) <= 0.0f) {
        return false;
    }
    const double now = NowSeconds();
    if (g_et.frozenSince == 0) {
        g_et.frozenSince = now;
        std::fprintf(stderr, "[netplay] race frozen before its intro\n");
    }
    static const char* test = std::getenv("WC_NET_TEST_HOLD");
    AnnounceIfReady();
    const bool connecting = g_et.announcePending && now - g_et.announceSince < 20.0;
    // Two minutes at most: the room's own deadlines end every wait well before that.
    if ((connecting || NetplayRuntime::HoldAtLine() || (test && now - g_et.frozenSince < std::atof(test))) &&
        now - g_et.frozenSince < 120.0) {
        return true;
    }
    g_et.released = true;
    std::fprintf(stderr, "[netplay] intro starts after %.1f s frozen\n", now - g_et.frozenSince);
    return false;
}

// Testing: WC_NET_DUMPCAR=<racer> appends that racer's car (scene object, 0x3000 bytes, and the
// racer object, 0x800 bytes, the racer table and every car's position) to /tmp/etcar.bin after every world tick, with the world clock.
void DumpCar() {
    static const char* e = std::getenv("WC_NET_DUMPCAR");
    if (!e || !g_et.inRace) return;
    const int racer = std::atoi(e);
    const uint32_t scene = RacerScene(racer);
    if (!scene) return;
    const uint32_t obj = R32(R32(kRacerTable) + uint32_t(racer) * 0x80 + 0x5C);
    static FILE* f = std::fopen("/tmp/etcar.bin", "wb");
    if (!f) return;
    const float t = RF(kWorldTime);
    std::fwrite(&t, 4, 1, f);
    std::fwrite(&scene, 4, 1, f);
    std::fwrite(&obj, 4, 1, f);
    for (uint32_t i = 0; i < 0x3000; i += 4) { const uint32_t v = R32(scene + i); std::fwrite(&v, 4, 1, f); }
    for (uint32_t i = 0; i < 0x800; i += 4) { const uint32_t v = R32(obj + i); std::fwrite(&v, 4, 1, f); }
    for (uint32_t i = 0; i < 6 * 0x80; i += 4) { const uint32_t v = R32(R32(kRacerTable) + i); std::fwrite(&v, 4, 1, f); }
    for (int r = 0; r < 6; ++r) {
        const uint32_t sc = RacerScene(r);
        for (uint32_t i = 0x28; i < 0x34; i += 4) { const uint32_t v = sc ? R32(sc + i) : 0; std::fwrite(&v, 4, 1, f); }
    }
    std::fflush(f);
}

// The race's simulation step (0x8017952C): asks the frame timer 0x801787B4(0x80430850) how many
// fixed ticks are due and runs the world tick 0x80177F40 that many times. While FreezeRace() says
// so, the ticks run with the world's pause flag (r13-0x2543, the one the pause menu uses) set:
// the world, its clock and the intro stand still while the race is still drawn.
extern "C" void ET_RaceSimStep_8017952c(CpuContext* ctx)
{
    const uint32_t oldSp = ctx->gpr[1];
    const uint32_t sp = oldSp - 0x10;
    Memory::Write32(sp, oldSp);
    ctx->gpr[1] = sp;
    ctx->gpr[3] = 1;
    Call(ctx, 0x802E4C18u);
    ctx->gpr[3] = 0x80430850u;
    const int32_t ticks = int32_t(Call(ctx, 0x801787B4u));
    const bool freeze = ticks > 0 && FreezeRace();
    for (int32_t i = 0; i < ticks; ++i) {
        if (freeze) Memory::Write8(kWorldPaused, 1);
        Call(ctx, 0x80177F40u);
        PoseGhostsForSim();
        DumpCar();
    }
    if (freeze) {
        g_et.pausedByUs = true;
    } else if (g_et.pausedByUs) {
        g_et.pausedByUs = false;
        Memory::Write8(kWorldPaused, 0);
    }
    ctx->gpr[1] = oldSp;
}
PPC_NATIVE_OVERRIDE_VOID(8F17952C, ET_RaceSimStep_8017952c, (CpuContext* ctx), (ctx));

} // namespace et_netplay_detail

namespace EtNetplay {
using namespace et_netplay_detail;


// Once a presented frame, after NetplayRuntime::Frame(): keeps the countdown at the start line
// until everyone in the race is there.
void Tick() {
    if (!NetplayRuntime::Active()) return;
    Registered();
    if (!g_et.inRace) return;
    const bool beforeGreen = R32(kDeityState) == 1 && IsGuestPointer(R32(kRacerTable));
    static bool lastBefore = false;
    if (beforeGreen != lastBefore) {
        lastBefore = beforeGreen;
        std::fprintf(stderr, "[netplay] before green: %d (clock %.2f)\n", int(beforeGreen), RF(kDeityClock));
    }
    if (!beforeGreen) {
        g_et.holding = false;
        return;
    }
    AnnounceIfReady();
    // Still connecting: wait at the line for up to 20 seconds, then race solo.
    const bool connecting = g_et.announcePending && NowSeconds() - g_et.announceSince < 20.0;
    if (connecting || NetplayRuntime::HoldAtLine()) {
        // The green flag waves when the world clock passes kDeityClock: keep it a second ahead.
        g_et.holding = true;
        const float later = RF(kWorldTime) + 1.0f;
        if (RF(kDeityClock) < later) WF(kDeityClock, later);
    } else {
        g_et.holding = false;
    }
}

} // namespace EtNetplay

namespace et_netplay_detail {

// Excite Race's race runner (0x8027E024, called by the Excite Race front end 0x8027E0C8 once a
// race and truck are picked): finds the contest's eve and index, then runs it through 0x8023BF4C
// -> 0x8023B9EC(eve, index, buf, extra, 0). Reimplemented to see each main race start and end;
// Challenge races (0x8026029C) don't come through here, so they stay solo.
extern "C" void ET_ExciteRaceRun_8027e024(CpuContext* ctx)
{
    const uint32_t buf = ctx->gpr[3], contestId = ctx->gpr[4], extra = ctx->gpr[5];
    const uint32_t oldSp = ctx->gpr[1];
    const uint32_t sp = oldSp - 0x30;
    Memory::Write32(sp, oldSp);
    ctx->gpr[1] = sp;

    ctx->gpr[3] = contestId;
    const uint32_t eve = R32(Call(ctx, 0x8001285Cu) + 4);
    ctx->gpr[3] = eve;
    const int32_t count = int32_t(R32(Call(ctx, 0x80012820u) + 0x70));
    int32_t index = -1;
    for (int32_t i = count - 1; i >= 0; --i) {
        ctx->gpr[3] = eve;
        ctx->gpr[4] = uint32_t(i);
        if (R32(Call(ctx, 0x80012870u)) == contestId) { index = i; break; }
    }

    Pick pick;
    pick.contestId = contestId;
    pick.eve = int32_t(eve);
    pick.contest = index;
    RaceStarting(ctx, pick);
    ctx->gpr[3] = eve;
    ctx->gpr[4] = uint32_t(index);
    ctx->gpr[5] = buf;
    ctx->gpr[6] = extra;
    ctx->gpr[7] = 0;
    Call(ctx, 0x8023B9ECu);
    DumpResult("excite race", buf, 0xB0);
    RaceEnded();
    ctx->gpr[1] = oldSp;
}
PPC_NATIVE_OVERRIDE_VOID(8F27E024, ET_ExciteRaceRun_8027e024, (CpuContext* ctx), (ctx));

// GameDoEve's contest runner (0x8023BEB8: li r6,0; li r7,0; b 0x8023B9EC), for -direct_to_track.
extern "C" void ET_RunContest_8023beb8(CpuContext* ctx)
{
    Pick pick;
    pick.eve = int32_t(ctx->gpr[3]);
    pick.contest = int32_t(ctx->gpr[4]);
    {
        const uint32_t save3 = ctx->gpr[3], save4 = ctx->gpr[4];
        pick.contestId = R32(Call(ctx, 0x80012870u));
        ctx->gpr[3] = save3;
        ctx->gpr[4] = save4;
    }
    const uint32_t r3 = ctx->gpr[3], r4 = ctx->gpr[4], r5 = ctx->gpr[5];
    RaceStarting(ctx, pick);
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = 0;
    ctx->gpr[7] = 0;
    Call(ctx, 0x8023B9ECu);
    DumpResult("contest", r5, 0xB0);
    RaceEnded();
}
PPC_NATIVE_OVERRIDE_VOID(8F23BEB8, ET_RunContest_8023beb8, (CpuContext* ctx), (ctx));

// Race render (0x8000B2AC), as the game has it, with the other players' trucks posed first.
extern "C" void ET_RaceRender_8000b2ac(CpuContext* ctx)
{
    ApplyGhosts();
    const uint32_t oldSp = ctx->gpr[1];
    const uint32_t sp = oldSp - 0x10;
    Memory::Write32(sp, oldSp);
    ctx->gpr[1] = sp;

    Call(ctx, 0x802C8530u);
    const uint32_t split = Call(ctx, 0x801DF060u);
    ctx->gpr[4] = split != 0 ? 0x8000B288u : 0x8000B210u;   // the two view callbacks
    ctx->gpr[3] = 1;
    Call(ctx, 0x801E81B8u);
    Call(ctx, 0x801DFFB4u);
    ctx->gpr[3] = 0;
    Call(ctx, 0x802C9A70u);
    if (Call(ctx, 0x801E8838u) != 0 && Call(ctx, 0x800217ACu) != 0) {
        ctx->gpr[3] = Call(ctx, 0x801E8838u) << 24;
        Call(ctx, 0x802C942Cu);
    }
    Call(ctx, 0x802C855Cu);
    Call(ctx, 0x801E85A4u);
    ctx->gpr[3] = 0;
    Call(ctx, 0x802D08C4u);
    Call(ctx, 0x802C2B48u);
    ctx->gpr[3] = 1;
    Call(ctx, 0x802D08C4u);

    ctx->gpr[1] = oldSp;
}
PPC_NATIVE_OVERRIDE_VOID(8F00B2AC, ET_RaceRender_8000b2ac, (CpuContext* ctx), (ctx));

} // namespace et_netplay_detail
