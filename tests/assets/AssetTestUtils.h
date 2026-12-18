#pragma once

#include <aether/assets/AssetDatabase.h>
#include <aether/platform/FileSystem.h>

#include <chrono>
#include <filesystem>
#include <initializer_list>
#include <random>
#include <string>
#include <string_view>

namespace aether::tests
{

// tests/data/assets: small source files for the importers.
inline fs::Path TestAssetPath(std::string_view name)
{
    return fs::Path(AETHER_TEST_DATA_DIR) / "assets" / fs::Path(name);
}

// A scratch project folder under the system temp directory, removed afterwards.
struct TempProject
{
    TempProject()
    {
        std::random_device random;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = std::filesystem::temp_directory_path() /
               ("aether_project_" + std::to_string(stamp) + "_" + std::to_string(random()));
        std::filesystem::create_directories(root / "Assets");
    }
    ~TempProject()
    {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    TempProject(const TempProject&) = delete;
    TempProject& operator=(const TempProject&) = delete;

    fs::Path Assets() const { return root / "Assets"; }

    // Copies test files into Assets/ (optionally into a subfolder).
    void Add(std::initializer_list<std::string_view> names, std::string_view folder = {}) const
    {
        const fs::Path target = folder.empty() ? Assets() : Assets() / fs::Path(folder);
        std::filesystem::create_directories(target);
        for (const std::string_view name : names)
        {
            std::filesystem::copy_file(TestAssetPath(name), target / fs::Path(name),
                                       std::filesystem::copy_options::overwrite_existing);
        }
    }

    // Rewrites a file and moves its modification time forward, so a scan surely sees the change.
    static void Touch(const fs::Path& path, std::span<const u8> bytes)
    {
        std::error_code ec;
        const auto before = std::filesystem::last_write_time(path, ec);
        fs::WriteBinary(path, bytes);
        std::filesystem::last_write_time(path, before + std::chrono::seconds(2), ec);
    }

    fs::Path root;
};

inline assets::AssetDatabaseDesc TestDatabaseDesc()
{
    assets::AssetDatabaseDesc desc;
    desc.watchFiles = false;
    return desc;
}

} // namespace aether::tests
