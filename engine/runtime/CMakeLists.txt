set(AETHER_RUNTIME_SOURCES
    include/aether/runtime/Application.h
    include/aether/runtime/CommandLine.h
    src/Application.cpp
    src/CommandLine.cpp)
set(AETHER_RUNTIME_DEPS Aether::Core Aether::Platform)
if(WIN32)
    list(APPEND AETHER_RUNTIME_SOURCES
        include/aether/runtime/RendererCommandLine.h
        src/RendererCommandLine.cpp)
    list(APPEND AETHER_RUNTIME_DEPS Aether::Render)
endif()

aether_add_module(Runtime
    SOURCES ${AETHER_RUNTIME_SOURCES}
    PUBLIC_DEPS ${AETHER_RUNTIME_DEPS})
