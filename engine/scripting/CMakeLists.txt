# Aether::Scripting - C# scripting: CoreCLR hosted through nethost and hostfxr, the binding layer (function
# pointer tables both ways), script components and hot reload. The C# half is scripting/AetherEngine.Scripting.
aether_add_module(Scripting
    SOURCES
        include/aether/scripting/ScriptEngine.h
        src/DotNetHost.cpp
        src/DotNetHost.h
        src/Interop.h
        src/ScriptEngine.cpp
    PUBLIC_DEPS
        Aether::Core
        Aether::Platform
        Aether::Reflection
        Aether::Scene
    PRIVATE_DEPS
        AetherNetHost)
target_compile_definitions(AetherScripting PUBLIC AETHER_HAS_SCRIPTING=1)
if(NOT WIN32)
    target_link_libraries(AetherScripting PRIVATE ${CMAKE_DL_LIBS})
endif()
# Programs that host scripts need the engine API in bin/managed.
add_dependencies(AetherScripting AetherScriptingApi)
