# User-facing build switches. Set them in CMakeUserPresets.json or with -D on the command line.
option(AETHER_BUILD_EDITOR "Build the AetherEditor executable" ON)
option(AETHER_BUILD_SAMPLES "Build the sample applications" ON)
option(AETHER_BUILD_TESTS "Build the unit tests (needs doctest)" ON)
option(AETHER_BUILD_SCRIPTING "Build the C# scripting assemblies with 'dotnet build' (milestone 5)" OFF)
option(AETHER_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
