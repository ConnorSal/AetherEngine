#pragma once

#include <aether/core/Types.h>

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aether::fs
{

using Path = std::filesystem::path;

std::optional<std::vector<u8>> ReadBinary(const Path& path);
std::optional<std::string> ReadText(const Path& path);

// Writes through a temporary file in the same folder and renames it over the target, so a crash never
// leaves a half-written scene or asset behind. Creates missing parent folders.
bool WriteBinary(const Path& path, std::span<const u8> data);
bool WriteText(const Path& path, std::string_view text);

bool Exists(const Path& path);
bool IsDirectory(const Path& path);
bool CreateDirectories(const Path& path);
bool Remove(const Path& path);
std::optional<u64> FileSize(const Path& path);

// Folder that holds the running executable.
Path GetExecutableDirectory();

} // namespace aether::fs
