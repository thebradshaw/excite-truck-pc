// Network Play quick menu (included by ui.cpp inside its anonymous namespace, so it shares the
// launcher's look and controller navigation).
//
// Opens on the open games list: press A on a game to join it, Host a game (one button), or Join
// with a code for private games. Name and colour are asked once and remembered; the server
// choices (cloud, this PC, a friend's PC) sit under Advanced. A connection check with the server
// runs before the game starts, so mistakes show here. The game gets everything through WC_NET_*
// environment variables (see UiNetplayEnv).

// --- Saved choices (LauncherDataDir()/netplay.txt, key=value lines) --------------------------

struct NetPrefs {
    std::string name, room, password, cloudServer, friendAddress;
    int color = 0;
    int game = 0;
    bool host = true;
    bool useCloud = true;      // false: hosting on this PC (host) or a friend's PC (joining)
    bool hostHere = false;     // Advanced: host games on this PC instead of the cloud
    bool viaFriend = false;    // Advanced: list and join games on a friend's PC
    bool privateGame = false;  // Host: only people with the code can join
    int port = netplay::kDefaultPort;
};

fs::path NetPrefsPath() { return LauncherDataDir() / "netplay.txt"; }

NetPrefs LoadNetPrefs() {
    NetPrefs p;
    p.cloudServer = ET_NETPLAY_SERVER;
    std::FILE* f = std::fopen(cfg::PathToUtf8(NetPrefsPath()).c_str(), "rb");
    if (!f) return p;
    // Settings saved by an older build (no "version=2" line) keep only the name and colour: their
    // server address and server choice were typed before the cloud server was built in, and would
    // otherwise send this PC somewhere other than the built-in server.
    struct Line { std::string k, v; };
    std::vector<Line> lines;
    bool current = false;
    char line[1024];
    while (std::fgets(line, sizeof line, f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        const size_t eq = s.find('=');
        if (eq == std::string::npos) continue;
        lines.push_back({s.substr(0, eq), s.substr(eq + 1)});
        if (lines.back().k == "version" && std::atoi(lines.back().v.c_str()) >= 2) current = true;
    }
    std::fclose(f);
    for (const Line& l : lines) {
        const std::string& k = l.k;
        const std::string& v = l.v;
        if (!current && k != "name" && k != "color") continue;
        if (k == "name") p.name = v;
        else if (k == "room") p.room = v;
        else if (k == "password") p.password = v;
        else if (k == "cloud_server" && !v.empty()) p.cloudServer = v;
        else if (k == "friend_address") p.friendAddress = v;
        else if (k == "color") p.color = std::atoi(v.c_str());
        else if (k == "game") p.game = std::atoi(v.c_str());
        else if (k == "host") p.host = v == "1";
        else if (k == "cloud") p.useCloud = v == "1";
        else if (k == "port") p.port = std::clamp(std::atoi(v.c_str()), 1024, 65535);
        else if (k == "host_here") p.hostHere = v == "1";
        else if (k == "via_friend") p.viaFriend = v == "1";
        else if (k == "private") p.privateGame = v == "1";
    }
    return p;
}

void SaveNetPrefs(const NetPrefs& p) {
    std::error_code ec;
    fs::create_directories(LauncherDataDir(), ec);
    std::FILE* f = std::fopen(cfg::PathToUtf8(NetPrefsPath()).c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "version=2\nname=%s\nroom=%s\npassword=%s\ncloud_server=%s\nfriend_address=%s\ncolor=%d\ngame=%d\nhost=%d\ncloud=%d\nport=%d\n"
                    "host_here=%d\nvia_friend=%d\nprivate=%d\n",
                 p.name.c_str(), p.room.c_str(), p.password.c_str(), p.cloudServer == ET_NETPLAY_SERVER ? "" : p.cloudServer.c_str(),
                 p.friendAddress.c_str(), p.color, p.game, p.host ? 1 : 0, p.useCloud ? 1 : 0, p.port, p.hostHere ? 1 : 0,
                 p.viaFriend ? 1 : 0, p.privateGame ? 1 : 0);
    std::fclose(f);
}

// --- Colours players can pick (shown over their vehicle in the race) --------------------------

struct NetColor {
    const char* name;
    uint32_t rgba;
};
const NetColor kNetColors[] = {
    {"Red", 0xE53935FF}, {"Orange", 0xFB8C00FF}, {"Yellow", 0xFDD835FF}, {"Green", 0x43A047FF},
    {"Cyan", 0x00ACC1FF}, {"Blue", 0x1E88E5FF},  {"Purple", 0x8E24AAFF}, {"Pink", 0xEC407AFF},
};
constexpr int kNetColorCount = int(std::size(kNetColors));
ImU32 NetImColor(uint32_t rgba) { return IM_COL32(rgba >> 24, (rgba >> 16) & 0xFF, (rgba >> 8) & 0xFF, 255); }

// --- State ---------------------------------------------------------------------------------------

enum NetScreen { kNetListScreen, kNetYouScreen, kNetHostScreen, kNetCodeScreen, kNetAdvancedScreen, kNetScreenCount };

struct NetMenu {
    bool open = false;
    int step = kNetListScreen;   // the screen shown (ET_LAUNCHER_NETSTEP picks one for screenshots)
    bool firstTime = false;      // asking for the name before the list, the first time
    NetPrefs prefs;
    char name[64] = {}, code[16] = {}, cloud[256] = {}, friendAddr[128] = {};
    std::unique_ptr<netplay::Session> check;
    double checkStarted = 0;
    int attempts = 0;            // new codes tried (hosting) or games tried (joining by code)
    bool joinByCode = false;
    std::string error;
    std::vector<std::pair<std::string, std::string>> env;   // for the game, once connected
    netplay::RoomBrowser browser;
    double lastRefresh = -100;
} g_net;

std::string NetBuild() { return std::string("excitepc-") + ET_LAUNCHER_VERSION; }
const char* NetGameKey(int game) { return game == 1 ? "excitebots" : "excite_truck"; }
int NetGameIndex(const std::string& key) { return key == "excitebots" ? 1 : key == "excite_truck" ? 0 : -1; }
double NetNow() { return SDL_GetTicks() / 1000.0; }

void CopyTo(char* dst, size_t n, const std::string& s) {
    std::snprintf(dst, n, "%s", s.c_str());
}

// Where the open games list comes from and where joins go: the cloud, or a friend's PC.
std::string NetListUrl() {
    const NetPrefs& p = g_net.prefs;
    if (p.viaFriend) return netplay::CleanText(g_net.friendAddr, 127);
    return netplay::CleanText(g_net.cloud, 255);
}

// What's wrong with the server settings, or "".
std::string NetServerProblem(bool hosting) {
    const NetPrefs& p = g_net.prefs;
    netplay::Url u;
    if (hosting && p.hostHere) return {};
    if (p.viaFriend) {
        if (netplay::CleanText(g_net.friendAddr, 127).empty()) return "Type your friend's address under Advanced.";
        if (!netplay::ParseUrl(g_net.friendAddr, u)) return "Your friend's address (under Advanced) isn't valid.";
        return {};
    }
    if (netplay::CleanText(g_net.cloud, 255).empty()) return "No Network Play server is set up yet. Type its address under Advanced.";
    if (!netplay::ParseUrl(g_net.cloud, u)) return "The server address under Advanced isn't valid.";
    return {};
}

void NetRefresh() {
    g_net.lastRefresh = NetNow();
    if (g_net.prefs.hostHere && !g_net.prefs.viaFriend) return;   // nothing to list from this PC until a game runs
    if (!NetServerProblem(false).empty()) return;
    g_net.browser.Refresh(NetListUrl());
}

void NetGoTo(int screen) {
    g_net.step = screen;
    g_net.error.clear();
    g_focus = 0;
    g_enterPage = true;
    g_helpItem = 0;
    if (screen == kNetListScreen) {
        SetHelp("Network Play", "Pick an open game to join it, or host your own. Up to 6 players race together, CPUs fill the "
                                "empty spots, stars are shared and the rank targets grow with the number of players.");
        NetRefresh();
    }
}

void NetplayOpen() {
    g_net.open = true;
    g_net.error.clear();
    g_net.check.reset();
    g_net.prefs = LoadNetPrefs();
    CopyTo(g_net.name, sizeof g_net.name, g_net.prefs.name);
    CopyTo(g_net.code, sizeof g_net.code, "");
    CopyTo(g_net.cloud, sizeof g_net.cloud, g_net.prefs.cloudServer);
    CopyTo(g_net.friendAddr, sizeof g_net.friendAddr, g_net.prefs.friendAddress);
    g_net.firstTime = netplay::CleanText(g_net.prefs.name, netplay::kMaxNameBytes).empty();
    g_net.browser = netplay::RoomBrowser{};
    NetGoTo(g_net.firstTime ? kNetYouScreen : kNetListScreen);
    if (g_net.firstTime) SetHelp("Welcome to Network Play", "First, the name and colour the others will see over your vehicle.");
}

void NetplayClose() {
    g_net.open = false;
    g_net.check.reset();
    g_net.browser = netplay::RoomBrowser{};
    g_focus = 0;
    g_helpItem = 0;
}

void NetplayBack() {
    if (g_net.check) {
        g_net.check.reset();
        return;
    }
    if (g_net.step == kNetListScreen || (g_net.step == kNetYouScreen && g_net.firstTime)) NetplayClose();
    else NetGoTo(kNetListScreen);
}

void SaveFromBuffers() {
    NetPrefs& p = g_net.prefs;
    p.name = netplay::CleanText(g_net.name, netplay::kMaxNameBytes);
    p.cloudServer = netplay::CleanText(g_net.cloud, 255);
    p.friendAddress = netplay::CleanText(g_net.friendAddr, 127);
    SaveNetPrefs(p);
}

// Starts the connection check for the room in prefs (host: opens it; else: joins it).
void NetStartCheck() {
    const NetPrefs& p = g_net.prefs;
    netplay::SessionConfig c;
    c.url = p.host && p.hostHere ? "" : NetListUrl();
    c.room = p.room;
    c.password = "";
    c.name = p.name;
    c.color = kNetColors[std::clamp(p.color, 0, kNetColorCount - 1)].rgba;
    c.game = NetGameKey(p.game);
    c.build = NetBuild();
    c.create = p.host;
    c.listed = p.host && !p.privateGame;
    g_net.check = std::make_unique<netplay::Session>(c);
    g_net.checkStarted = NetNow();
}

// The game is good to go: hand it the room and start it.
void NetLaunch() {
    const NetPrefs& p = g_net.prefs;
    char color[16];
    std::snprintf(color, sizeof color, "%08X", kNetColors[std::clamp(p.color, 0, kNetColorCount - 1)].rgba);
    const bool here = p.host && p.hostHere;
    g_net.env = {
        {"WC_NET_URL", here ? "ws://127.0.0.1:" + std::to_string(p.port) : NetListUrl()},
        {"WC_NET_ROOM", p.room},
        {"WC_NET_PASSWORD", ""},
        {"WC_NET_NAME", p.name},
        {"WC_NET_COLOR", color},
        {"WC_NET_CREATE", p.host ? "1" : "0"},
        {"WC_NET_LISTED", p.host && !p.privateGame ? "1" : "0"},
        {"WC_NET_BUILD", NetBuild()},
        {"WC_NET_GAME", NetGameKey(p.game)},
    };
    if (here) g_net.env.push_back({"WC_NET_HOST_PORT", std::to_string(p.port)});
    SaveNetPrefs(p);
    g_game = GameAt(p.game);
    g_action = UiAction::LaunchNetplay;
    NetplayClose();
}

void NetHost() {
    SaveFromBuffers();
    NetPrefs& p = g_net.prefs;
    g_net.error = NetServerProblem(true);
    if (!g_net.error.empty()) return;
    p.host = true;
    p.room = netplay::NewRoomCode();
    g_net.attempts = 0;
    if (p.hostHere) {
        // The game runs the room itself. Make sure the port is free first.
        netplay::RelayServer probe;
        std::string error;
        if (!probe.Start(uint16_t(p.port), &error)) {
            g_net.error = error;
            return;
        }
        probe.Stop();
        NetLaunch();
        return;
    }
    NetStartCheck();
}

void NetJoin(const std::string& code, int game, bool byCode) {
    SaveFromBuffers();
    NetPrefs& p = g_net.prefs;
    g_net.error = NetServerProblem(false);
    if (!g_net.error.empty()) return;
    p.host = false;
    p.room = code;
    p.game = std::clamp(game, 0, kGameCount - 1);
    g_net.attempts = 0;
    g_net.joinByCode = byCode;
    NetStartCheck();
}

void PumpNetCheck() {
    if (g_net.open && g_net.step == kNetListScreen && !g_net.check && NetNow() - g_net.lastRefresh > 4.0 &&
        g_net.browser.GetState() != netplay::RoomBrowser::State::Asking) {
        NetRefresh();
    }
    g_net.browser.Update();
    if (!g_net.check) return;
    g_net.check->Update();
    const auto status = g_net.check->GetStatus();
    NetPrefs& p = g_net.prefs;
    if (status == netplay::Session::Status::InRoom) {
        g_net.check.reset();   // leave; the game joins (or opens) the room again in a moment
        NetLaunch();
    } else if (status == netplay::Session::Status::Failed) {
        const auto code = netplay::ErrorCode(g_net.check->FailCode());
        const std::string why = g_net.check->Error();
        g_net.check.reset();
        if (p.host && code == netplay::ErrorCode::RoomExists && ++g_net.attempts < 5) {
            p.room = netplay::NewRoomCode();   // that code is taken: draw another
            NetStartCheck();
        } else if (!p.host && g_net.joinByCode && code == netplay::ErrorCode::WrongGame && ++g_net.attempts < 2) {
            p.game = 1 - p.game;               // a code doesn't say which game: try the other one
            NetStartCheck();
        } else {
            g_net.error = !why.empty() ? why : "Couldn't reach the server. Check your internet connection.";
            NetRefresh();   // the list may be out of date (a game that just closed)
        }
    } else if (NetNow() - g_net.checkStarted > 15.0) {
        g_net.error = "The server didn't answer. Check your internet connection (or the address under Advanced).";
        g_net.check.reset();
    }
}

// --- Drawing -------------------------------------------------------------------------------------

// A big two-line choice button (title and a line under it). Returns true when pressed.
bool NetBigChoice(const char* title, const char* line, const char* help, float width, bool selected, bool enabled = true,
                  ImU32 accent = 0) {
    const float h = F.label->FontSize + F.body->FontSize + S(30);
    const bool clicked = ImGui::InvisibleButton(title, ImVec2(width, h));
    const bool pressed = NavItemDone(clicked, title, help, selected) && enabled;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const bool hot = ItemHasFocus();
    draw->AddRectFilled(min, max, hot && enabled ? IM_COL32(255, 182, 56, 60) : IM_COL32(255, 255, 255, enabled ? 14 : 6), S(8));
    draw->AddRect(min, max, hot ? kAmber : selected ? IM_COL32(255, 182, 56, 150) : IM_COL32(255, 255, 255, 50), S(8), 0, hot ? S(2) : S(1));
    float x = min.x + S(16);
    if (accent) {
        draw->AddCircleFilled(ImVec2(x + S(6), min.y + S(10) + F.label->FontSize * 0.5f), S(6), accent, 20);
        x += S(20);
    }
    draw->AddText(F.label, F.label->FontSize, ImVec2(x, min.y + S(10)), !enabled ? kTextOff : hot ? kAmber : kText, title);
    draw->AddText(F.body, F.body->FontSize, ImVec2(min.x + S(16), min.y + S(14) + F.label->FontSize), kTextDim, line, nullptr,
                  width - S(32));
    return pressed;
}

// A labelled text box. A / Enter (or a click) starts typing; Enter or a click elsewhere ends it.
void NetTextRow(const char* label, const char* help, char* buf, size_t size, ImGuiInputTextFlags flags = 0, const char* hint = "") {
    ImGui::Dummy(ImVec2(0, S(4)));
    ImGui::Indent(S(8));
    ImGui::GetWindowDrawList()->AddText(F.label, F.label->FontSize, ImGui::GetCursorScreenPos(), kText, label);
    ImGui::Dummy(ImVec2(0, F.label->FontSize + S(4)));
    NavRow();
    ImGui::PushFont(F.body);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(255, 255, 255, 20));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(10), S(7)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, S(6));
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - S(16));
    ImGui::InputTextWithHint((std::string("##") + label).c_str(), hint, buf, size, flags);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    ImGui::PopFont();
    const ImGuiID id = ImGui::GetItemID();
    const bool active = ImGui::IsItemActive();
    if (NavItemDone(ImGui::IsItemActivated(), label, help) && g_activatedByNav) {
        ImGui::ActivateItemByID(id);
    }
    if (ItemHasFocus() || active) {
        FocusFrame(ImGui::GetWindowDrawList(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    }
    ImGui::Unindent(S(8));
    ImGui::Dummy(ImVec2(0, S(6)));
}

void NetColorRow() {
    ImGui::Dummy(ImVec2(0, S(4)));
    ImGui::Indent(S(8));
    ImGui::GetWindowDrawList()->AddText(F.label, F.label->FontSize, ImGui::GetCursorScreenPos(), kText, "Colour");
    ImGui::Dummy(ImVec2(0, F.label->FontSize + S(4)));
    NavRow();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (int i = 0; i < kNetColorCount; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, S(10));
        ImGui::PushID(i);
        const float d = S(34);
        const bool clicked = ImGui::InvisibleButton("swatch", ImVec2(d, d));
        ImGui::PopID();
        const bool selected = g_net.prefs.color == i;
        const std::string help = std::string(kNetColors[i].name) + ": your name and marker show in this colour in the race.";
        if (NavItemDone(clicked, "Colour", help.c_str(), selected)) g_net.prefs.color = i;
        const ImVec2 c((ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                       (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
        draw->AddCircleFilled(c, d * 0.40f, NetImColor(kNetColors[i].rgba), 28);
        if (selected) draw->AddCircle(c, d * 0.48f, kText, 28, S(2.5f));
        if (ItemHasFocus()) draw->AddCircle(c, d * 0.54f, kAmber, 28, S(2));
    }
    ImGui::Unindent(S(8));
    ImGui::Dummy(ImVec2(0, S(8)));
}

// The open games list.
void DrawNetGames(float avail) {
    const NetPrefs& p = g_net.prefs;
    ImGui::Dummy(ImVec2(0, S(4)));
    ImGui::Indent(S(8));
    NavRow();
    const float w = (avail - S(12)) * 0.5f;
    if (NetBigChoice("Host a game", p.privateGame ? "Open a private game: friends join with its code." : "Open a game anyone can join from this list.",
                     "Open your own game. Pick the game and who can join on the next screen.", w, false)) {
        NetGoTo(kNetHostScreen);
    }
    ImGui::SameLine(0.0f, S(12));
    if (NetBigChoice("Join with a code", "Type the 4-letter code of a friend's game.",
                     "Join a private game by the code the host sees at the top of their screen.", w, false)) {
        NetGoTo(kNetCodeScreen);
    }
    ImGui::Dummy(ImVec2(0, S(10)));

    const auto state = g_net.browser.GetState();
    std::string where = p.viaFriend ? "OPEN GAMES ON YOUR FRIEND'S PC" : "OPEN GAMES";
    SpacedText(ImGui::GetWindowDrawList(), F.small, F.small->FontSize, ImGui::GetCursorScreenPos(), kAmber, where.c_str(), S(2));
    ImGui::Dummy(ImVec2(0, F.small->FontSize + S(6)));

    const std::string problem = NetServerProblem(false);
    if (p.hostHere && !p.viaFriend) {
        std::string text = "You host on this PC (Advanced). Friends pick A FRIEND'S PC under Advanced and type ";
        const auto addrs = netplay::LocalAddresses();
        for (size_t i = 0; i < addrs.size() && i < 3; ++i) text += (i ? " or " : "") + addrs[i];
        if (addrs.empty()) text += "your PC's address";
        text += "; friends outside your home need port " + std::to_string(p.port) + " (TCP) open, or a tool like Tailscale.";
        Paragraph(text);
    } else if (!problem.empty()) {
        Paragraph(problem);
    } else if (!g_net.browser.EverAnswered()) {
        Paragraph(state == netplay::RoomBrowser::State::Failed ? "Couldn't get the list: " + g_net.browser.Error()
                                                                 : "Looking for open games...");
    } else if (g_net.browser.Rooms().empty()) {
        Paragraph("No open games right now. Host one, or join a friend's private game with its code. The list updates by itself.");
    } else {
        for (const netplay::RoomInfo& room : g_net.browser.Rooms()) {
            const int game = NetGameIndex(room.game);
            const bool full = room.players >= netplay::kMaxPlayers;
            const bool sameBuild = room.build == NetBuild();
            const bool ok = game >= 0 && sameBuild && !full;
            const std::string title = room.host + "  \xC2\xB7  " + (game >= 0 ? Game(GameAt(game)).title : "Another game");
            std::string line = std::to_string(room.players) + " of 6 players";
            if (!room.activity.empty()) line += "  \xC2\xB7  " + room.activity;
            if (!sameBuild) line = "Different version of Excite PC: everyone needs the same version to play together.";
            else if (full) line = "Full (6 players).";
            ImGui::PushID(room.code.c_str());
            NavRow();
            const std::string help = ok ? "Join " + room.host + "'s game." : line;
            if (NetBigChoice(title.c_str(), line.c_str(), help.c_str(), avail, false, ok)) NetJoin(room.code, game, false);
            ImGui::PopID();
            ImGui::Dummy(ImVec2(0, S(6)));
        }
    }
    ImGui::Unindent(S(8));
}

void DrawNetplay(float W, float H, float margin, float footer) {
    PumpNetCheck();
    if (!g_net.open) return;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    NetPrefs& p = g_net.prefs;

    const float panelW = std::min(W - margin * 2.0f, S(720));
    const float panelH = std::min(H - margin * 2.0f - footer, S(640));
    const ImVec2 min((W - panelW) * 0.5f, std::max(margin, (H - footer - panelH) * 0.5f));
    const ImVec2 max(min.x + panelW, min.y + panelH);
    draw->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(8, 6, 10, 140));
    Panel(draw, min, max);

    // Title, and who I am on the right.
    const char* titles[] = {"PLAY ONLINE", "YOUR NAME AND COLOUR", "HOST A GAME", "JOIN WITH A CODE", "ADVANCED"};
    SpacedText(draw, F.small, F.small->FontSize, ImVec2(min.x + S(26), min.y + S(22)), kAmber, "NETWORK PLAY", S(3));
    if (!p.name.empty() && g_net.step != kNetYouScreen) {
        const float tw = F.body->CalcTextSizeA(F.body->FontSize, FLT_MAX, 0.0f, p.name.c_str()).x;
        const ImVec2 at(max.x - S(26) - tw, min.y + S(20));
        draw->AddCircleFilled(ImVec2(at.x - S(12), at.y + F.body->FontSize * 0.5f), S(6),
                              NetImColor(kNetColors[std::clamp(p.color, 0, kNetColorCount - 1)].rgba), 20);
        draw->AddText(F.body, F.body->FontSize, at, kText, p.name.c_str());
    }
    ShadowText(draw, F.title, F.title->FontSize, ImVec2(min.x + S(26), min.y + S(28) + F.small->FontSize), kText, titles[g_net.step]);

    // Help line at the bottom of the panel.
    const float helpH = F.body->FontSize * 3.2f + F.label->FontSize;
    const float buttonsY = max.y - S(22) - F.label->FontSize - S(16);
    const ImVec2 helpMin(min.x + S(26), buttonsY - helpH - S(6));
    draw->AddText(F.label, F.label->FontSize, helpMin, g_net.error.empty() && !g_helpError ? kAmber : kError,
                  g_net.error.empty() ? g_helpTitle.c_str() : "Can't connect");
    draw->AddText(F.body, F.body->FontSize, ImVec2(helpMin.x, helpMin.y + F.label->FontSize + S(4)), g_net.error.empty() ? kTextDim : kText,
                  g_net.error.empty() ? g_helpText.c_str() : g_net.error.c_str(), nullptr, panelW - S(52));

    // The screen's content.
    const float contentTop = min.y + S(40) + F.small->FontSize + F.title->FontSize;
    ImGui::SetCursorScreenPos(ImVec2(min.x + S(18), contentTop));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(8), S(4)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(S(8), S(2)));
    ImGui::BeginChild("netplay", ImVec2(panelW - S(36), helpMin.y - contentTop - S(8)), ImGuiChildFlags_AlwaysUseWindowPadding);
    g_navRegion = kPageRegion;
    const float avail = ImGui::GetContentRegionAvail().x - S(16);

    // While connecting, one line instead of the screen.
    if (g_net.check) {
        ImGui::Dummy(ImVec2(0, S(8)));
        ImGui::Indent(S(8));
        const char* dots[] = {"", ".", "..", "..."};
        const std::string what = std::string(p.host ? "Opening your game" : "Joining the game") + dots[(SDL_GetTicks() / 300) % 4];
        Paragraph(what, kText);
        ImGui::Dummy(ImVec2(0, S(8)));
        NavRow();
        if (PageButton("Stop", "Stop connecting (B).")) g_net.check.reset();
        ImGui::Unindent(S(8));
    } else switch (g_net.step) {
        case kNetListScreen:
            DrawNetGames(avail);
            break;
        case kNetYouScreen: {
            NetTextRow("Your name", "Shown over your vehicle and in the open games list.", g_net.name, sizeof g_net.name, 0, "e.g. Chris");
            NetColorRow();
            ImGui::Indent(S(8));
            NavRow();
            if (PageButton(g_net.firstTime ? "Continue" : "Done", "Save your name and colour.")) {
                if (netplay::CleanText(g_net.name, netplay::kMaxNameBytes).empty()) {
                    SetHelp("Not yet", "Type the name the others will see over your vehicle.", true);
                    g_helpItem = g_focus;
                } else {
                    SaveFromBuffers();
                    g_net.firstTime = false;
                    NetGoTo(kNetListScreen);
                }
            }
            ImGui::Unindent(S(8));
            break;
        }
        case kNetHostScreen: {
            ImGui::Dummy(ImVec2(0, S(4)));
            ImGui::Indent(S(8));
            const float w = (avail - S(12)) * 0.5f;
            NavRow();
            for (int g = 0; g < kGameCount; ++g) {
                if (g > 0) ImGui::SameLine(0.0f, S(12));
                const char* line = g == 0 ? "Main races: Excite, Tree Runs and more." : "Main races (not the poker races yet).";
                if (NetBigChoice(Game(GameAt(g)).title, line, "Everyone in your game plays this one.", w, p.game == g)) p.game = g;
            }
            ImGui::Unindent(S(8));
            ImGui::Dummy(ImVec2(0, S(6)));
            int who = p.privateGame ? 1 : 0;
            if (ChoiceRow("Who can join", "Anyone: your game shows in everyone's open games list. Code only: it stays off the list, "
                                          "and friends join with the 4-letter code shown at the top of your screen.",
                          {"ANYONE", "CODE ONLY"}, who)) {
                p.privateGame = who == 1;
            }
            ImGui::Indent(S(8));
            Paragraph("In the game, pick any race as usual: the others get 20 seconds to join it. Your game's code shows at the "
                      "top left of your screen.");
            ImGui::Dummy(ImVec2(0, S(8)));
            NavRow();
            if (PageButton("Open the game", "Start the game and open your Network Play game.")) NetHost();
            ImGui::Unindent(S(8));
            break;
        }
        case kNetCodeScreen: {
            NetTextRow("Code", "The 4-letter code at the top left of the host's screen. Capitals don't matter.", g_net.code,
                       sizeof g_net.code, ImGuiInputTextFlags_CharsUppercase, "e.g. KQ7M");
            ImGui::Indent(S(8));
            NavRow();
            if (PageButton("Join", "Join the game with this code.")) {
                const std::string code = netplay::CleanRoomCode(g_net.code);
                if (code.empty()) {
                    SetHelp("Not yet", "Type the code the host gave you.", true);
                    g_helpItem = g_focus;
                } else {
                    NetJoin(code, p.game, true);
                }
            }
            ImGui::Unindent(S(8));
            break;
        }
        case kNetAdvancedScreen: {
            int where = p.viaFriend ? 2 : p.hostHere ? 1 : 0;
            if (ChoiceRow("Server", "Cloud (default): friends anywhere, nothing to set up. Host on this PC: your games run on your "
                                    "PC. A friend's PC: join games a friend hosts on theirs.",
                          {"CLOUD", "HOST ON THIS PC", "A FRIEND'S PC"}, where)) {
                p.hostHere = where == 1;
                p.viaFriend = where == 2;
            }
            if (where == 0) {
                NetTextRow("Cloud server address", "The Network Play server, like wss://excite-netplay.name.workers.dev. Builds come with "
                                                   "it filled in.", g_net.cloud, sizeof g_net.cloud, 0, "wss://...");
            }
            if (where == 2) {
                NetTextRow("Friend's address", "Your friend's IP address, as their launcher shows it (port 47630 unless they changed it).",
                           g_net.friendAddr, sizeof g_net.friendAddr, 0, "192.168.1.20");
            }
            if (where == 1) {
                std::string text = "Friends choose A FRIEND'S PC here and type ";
                const auto addrs = netplay::LocalAddresses();
                for (size_t i = 0; i < addrs.size() && i < 3; ++i) text += (i ? " or " : "") + addrs[i];
                if (addrs.empty()) text += "(no network found)";
                text += ". Friends outside your home need port " + std::to_string(p.port) +
                        " (TCP) forwarded on your router, or a network tool like Tailscale.";
                ImGui::Indent(S(8));
                Paragraph(text);
                ImGui::Unindent(S(8));
            }
            ImGui::Indent(S(8));
            ImGui::Dummy(ImVec2(0, S(6)));
            NavRow();
            if (PageButton("Done", "Save and go back to the open games.")) {
                SaveFromBuffers();
                NetGoTo(kNetListScreen);
            }
            ImGui::Unindent(S(8));
            break;
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);

    // Back (or Close), and on the list: Name and colour, Advanced.
    g_navRegion = kHomeBottomRegion;
    NavRow();
    const bool closes = g_net.step == kNetListScreen || (g_net.step == kNetYouScreen && g_net.firstTime);
    if (TextLink(closes ? "Close" : "Back", closes ? "Close Network Play (B)." : "Back to the open games (B).",
                 ImVec2(min.x + S(18), buttonsY))) {
        NetplayBack();
    }
    if (g_net.step == kNetListScreen && !g_net.check) {
        const float wa = TextLinkWidth("Advanced"), wn = TextLinkWidth("Name and colour");
        if (TextLink("Name and colour", "Change the name and colour the others see over your vehicle.",
                     ImVec2(max.x - S(18) - wa - S(10) - wn, buttonsY))) {
            NetGoTo(kNetYouScreen);
        }
        if (TextLink("Advanced", "Server settings: the cloud (default), hosting on this PC, or joining a friend's PC.",
                     ImVec2(max.x - S(18) - wa, buttonsY))) {
            NetGoTo(kNetAdvancedScreen);
        }
    }
}

// The Network Play button on the home screen, on the line between the two games, below the logos.
void DrawNetplayButton(ImVec2 centre) {
    const char* label = "NETWORK PLAY";
    const float fontSize = F.small->FontSize * 0.95f;
    const ImVec2 text = SpacedTextSize(F.small, fontSize, label, S(1.2f));
    const ImVec2 size(text.x + S(26), text.y + S(24));
    const ImVec2 min(centre.x - size.x * 0.5f, centre.y - size.y * 0.5f), max(min.x + size.x, min.y + size.y);
    g_navRegion = kNetButtonRegion;
    NavRow();
    ImGui::SetCursorScreenPos(min);
    const bool clicked = ImGui::InvisibleButton("netplay", size);
    const bool pressed = NavItemDone(clicked, "Network Play",
                                     "Race with friends online: open a room or join one. Up to 6 players in a race; "
                                     "CPUs fill the other spots and stars are shared.");
    const bool hot = ItemHasFocus() || ImGui::IsItemHovered();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float r = size.y * 0.5f;
    draw->AddRectFilled(ImVec2(min.x + S(2), min.y + S(3)), ImVec2(max.x + S(2), max.y + S(3)), IM_COL32(10, 6, 4, 120), r);
    draw->AddRectFilled(min, max, hot ? IM_COL32(255, 182, 56, 235) : IM_COL32(18, 20, 36, 235), r);
    draw->AddRect(min, max, hot ? IM_COL32(255, 230, 190, 255) : kAmber, r, 0, S(1.8f));
    SpacedText(draw, F.small, fontSize, ImVec2(centre.x - text.x * 0.5f, centre.y - text.y * 0.5f),
               hot ? IM_COL32(24, 16, 8, 255) : kText, label, S(1.2f));
    if (pressed) NetplayOpen();
}
