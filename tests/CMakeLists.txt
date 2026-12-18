find_package(doctest CONFIG REQUIRED)
include(doctest) # doctest_discover_tests, shipped with doctest's CMake package

aether_add_executable(AetherTests
    FOLDER "Tests"
    SOURCES
        TestMain.cpp
        core/AssertTests.cpp
        core/LogTests.cpp
        core/MathTests.cpp
        platform/ClockTests.cpp
        platform/FileSystemTests.cpp
        runtime/CommandLineTests.cpp
    DEPS
        Aether::Engine
        doctest::doctest)

# One CTest entry per test case, so 'ctest -R Mat4' and IDE test explorers work.
doctest_discover_tests(AetherTests ADD_LABELS 1)
