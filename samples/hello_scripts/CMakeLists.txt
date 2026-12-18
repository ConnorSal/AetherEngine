# The sample's C# scripts, built with 'dotnet build' into bin/Scripts (where the editor finds them too).
aether_add_dotnet_build(HelloScriptsScripts
    PROJECT "${CMAKE_CURRENT_SOURCE_DIR}/Scripts/HelloScripts.csproj"
    DEPENDS AetherScriptingApi)

aether_add_executable(HelloScripts
    FOLDER "Samples"
    SOURCES Main.cpp
    DEPS Aether::Engine)
add_dependencies(HelloScripts HelloScriptsScripts)

if(AETHER_BUILD_TESTS)
    # Smoke test: start .NET, load the scripts, build the scene and run it for 120 frames. Needs a GPU, so CI
    # skips 'smoke'.
    add_test(NAME smoke.HelloScripts COMMAND HelloScripts --reset --max-frames 120)
    set_tests_properties(smoke.HelloScripts PROPERTIES LABELS "smoke" TIMEOUT 60)
endif()
