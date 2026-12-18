# C# scripting assemblies, built with 'dotnet build' (needs the .NET 10 SDK).
# Milestone 5 adds the native host (nethost/hostfxr) and the binding layer; today this only builds the
# managed API skeleton so the target exists and stays compiling.
find_program(AETHER_DOTNET NAMES dotnet REQUIRED)

set(AETHER_SCRIPTING_PROJECT "${CMAKE_CURRENT_SOURCE_DIR}/AetherEngine.Scripting/AetherEngine.Scripting.csproj")
set(AETHER_SCRIPTING_OUT "${CMAKE_BINARY_DIR}/bin/managed")

add_custom_target(AetherScripting ALL
    COMMAND ${AETHER_DOTNET} build "${AETHER_SCRIPTING_PROJECT}"
        --configuration $<IF:$<CONFIG:Debug>,Debug,Release>
        --output "${AETHER_SCRIPTING_OUT}"
        --nologo
    COMMENT "Building C# scripting assemblies"
    VERBATIM)
set_target_properties(AetherScripting PROPERTIES FOLDER "Scripting")
