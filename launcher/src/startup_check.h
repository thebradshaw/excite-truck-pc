// Finds out from a game's own log whether its last run died while starting up on Vulkan.
#pragma once

#include <filesystem>
#include <string>

// `logs` is <install dir>/UserData/Logs. Returns the name of the newest run's folder when that run
// asked for Vulkan and crashed before the renderer was ready, else an empty string (the run got
// past that point, is still starting, or used something else).
std::string FindVulkanStartupCrash(const std::filesystem::path& logs);
