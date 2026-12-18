#include <aether/platform/FileSystem.h>

#include <doctest/doctest.h>

#include <array>
#include <chrono>

using namespace aether;

namespace
{

// A unique scratch folder under the system temp directory, removed afterwards.
struct TempDir
{
    TempDir()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("aether_tests_" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    fs::Path path;
};

} // namespace

TEST_SUITE("FileSystem")
{
    TEST_CASE("Text round trip creates parent folders")
    {
        TempDir dir;
        const fs::Path file = dir.path / "nested" / "scene.txt";
        REQUIRE(fs::WriteText(file, "root:\n  id: 42\n"));
        CHECK(fs::Exists(file));
        CHECK(fs::FileSize(file) == 15u);

        const auto text = fs::ReadText(file);
        REQUIRE(text.has_value());
        CHECK(*text == "root:\n  id: 42\n");
    }

    TEST_CASE("Binary round trip and overwrite leaves no temp file")
    {
        TempDir dir;
        const fs::Path file = dir.path / "data.bin";
        const std::array<u8, 4> first{0, 1, 2, 255};
        const std::array<u8, 2> second{7, 8};
        REQUIRE(fs::WriteBinary(file, first));
        REQUIRE(fs::WriteBinary(file, second));

        const auto bytes = fs::ReadBinary(file);
        REQUIRE(bytes.has_value());
        CHECK(*bytes == std::vector<u8>{7, 8});
        fs::Path temp = file;
        temp += ".tmp";
        CHECK_FALSE(fs::Exists(temp));
    }

    TEST_CASE("Missing files report failure")
    {
        TempDir dir;
        CHECK_FALSE(fs::ReadBinary(dir.path / "missing.bin").has_value());
        CHECK_FALSE(fs::FileSize(dir.path / "missing.bin").has_value());
        CHECK_FALSE(fs::Remove(dir.path / "missing.bin"));
    }

    TEST_CASE("Executable directory exists")
    {
        CHECK(fs::IsDirectory(fs::GetExecutableDirectory()));
    }
}
