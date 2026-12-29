#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace tessel {
// File I/O only. Replay still checks the format, graph, models and views.
// Reads a regular file of at most 64 MiB.
std::string loadRecording(const std::filesystem::path& path);
// Publish the completed bytes to a new path. Never replaces an existing entry.
void saveNewRecording(const std::filesystem::path& path,std::string_view tape);
}
