#include "startup_check.h"

#include <cstdlib>
#include <fstream>
#include <system_error>

namespace fs = std::filesystem;

namespace {

// Run folders are named <product>_<seconds since 1970>_pid<pid>. Returns 0 for anything else.
long long RunTime(const std::string& name) {
    const size_t pid = name.rfind("_pid");
    if (pid == std::string::npos || pid == 0) return 0;
    const size_t start = name.rfind('_', pid - 1);
    return start == std::string::npos ? 0 : std::strtoll(name.c_str() + start + 1, nullptr, 10);
}

// Everything looked for is written in the first moments of a run.
std::string ReadStart(const fs::path& path) {
    std::string text(256 * 1024, '\0');
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    in.read(text.data(), std::streamsize(text.size()));
    text.resize(size_t(in.gcount()));
    return text;
}

bool HasCrashReport(const fs::path& run) {
    std::error_code ec;
    for (fs::directory_iterator it(run, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename().u8string();
        if (name.starts_with(u8"crash_")) return true;
    }
    return false;
}

} // namespace

std::string FindVulkanStartupCrash(const fs::path& logs) {
    fs::path newest;
    std::string newestName;
    long long newestTime = 0;
    std::error_code ec;
    for (fs::directory_iterator it(logs, ec), end; !ec && it != end; it.increment(ec)) {
        const auto utf8 = it->path().filename().u8string();
        const std::string name(utf8.begin(), utf8.end());
        const long long time = RunTime(name);
        if (time > newestTime) {
            newestTime = time;
            newestName = name;
            newest = it->path();
        }
    }
    if (newest.empty()) return {};

    const std::string log = ReadStart(newest / "console.log");
    const auto has = [&log](const char* text) { return log.find(text) != std::string::npos; };
    if (!has("Requested graphics backend: Vulkan")) return {};
    if (has("Using framebuffer size")) return {};   // the renderer came up: any crash was later
    // A game that is still starting looks the same up to here. The memory summary is only written
    // when a run ends, and before the error box, so it is there while the box is still open.
    if (!has("shutdown summary") && !HasCrashReport(newest)) return {};
    return newestName;
}
