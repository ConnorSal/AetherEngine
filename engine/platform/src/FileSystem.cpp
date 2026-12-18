#include <aether/core/Log.h>
#include <aether/platform/FileSystem.h>

#include <SDL3/SDL_filesystem.h>

#include <cstdio>
#include <fstream>

namespace aether::fs
{
namespace
{

constexpr std::string_view kLogCategory = "FileSystem";

template<typename Container>
std::optional<Container> ReadAll(const Path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
    {
        AE_LOG_ERROR(kLogCategory, "Cannot open '{}' for reading", path.string());
        return std::nullopt;
    }
    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    Container data;
    data.resize(static_cast<usize>(size));
    if (size > 0 && !file.read(reinterpret_cast<char*>(data.data()), size))
    {
        AE_LOG_ERROR(kLogCategory, "Failed reading '{}'", path.string());
        return std::nullopt;
    }
    return data;
}

} // namespace

std::optional<std::vector<u8>> ReadBinary(const Path& path)
{
    return ReadAll<std::vector<u8>>(path);
}

std::optional<std::string> ReadText(const Path& path)
{
    return ReadAll<std::string>(path);
}

bool WriteBinary(const Path& path, std::span<const u8> data)
{
    std::error_code ec;
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path(), ec);
    }

    Path temp = path;
    temp += ".tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file)
        {
            AE_LOG_ERROR(kLogCategory, "Cannot open '{}' for writing", temp.string());
            return false;
        }
        file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        file.flush();
        if (!file)
        {
            AE_LOG_ERROR(kLogCategory, "Failed writing '{}'", temp.string());
            file.close();
            std::filesystem::remove(temp, ec);
            return false;
        }
    }

    std::filesystem::rename(temp, path, ec);
    if (ec)
    {
        AE_LOG_ERROR(kLogCategory, "Cannot replace '{}': {}", path.string(), ec.message());
        std::filesystem::remove(temp, ec);
        return false;
    }
    return true;
}

bool WriteText(const Path& path, std::string_view text)
{
    return WriteBinary(path, std::span(reinterpret_cast<const u8*>(text.data()), text.size()));
}

bool Exists(const Path& path)
{
    std::error_code ec;
    return std::filesystem::exists(path, ec);
}

bool IsDirectory(const Path& path)
{
    std::error_code ec;
    return std::filesystem::is_directory(path, ec);
}

bool CreateDirectories(const Path& path)
{
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    return !ec && IsDirectory(path);
}

bool Remove(const Path& path)
{
    std::error_code ec;
    return std::filesystem::remove(path, ec) && !ec;
}

std::optional<u64> FileSize(const Path& path)
{
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec)
    {
        return std::nullopt;
    }
    return static_cast<u64>(size);
}

Path GetExecutableDirectory()
{
    const char* base = SDL_GetBasePath(); // owned by SDL, cached
    if (!base)
    {
        std::error_code ec;
        return std::filesystem::current_path(ec);
    }
    return Path(std::u8string_view(reinterpret_cast<const char8_t*>(base)));
}

} // namespace aether::fs
