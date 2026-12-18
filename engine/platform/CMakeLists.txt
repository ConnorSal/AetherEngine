find_package(SDL3 CONFIG REQUIRED)

aether_add_module(Platform
    SOURCES
        include/aether/platform/Clock.h
        include/aether/platform/Event.h
        include/aether/platform/FileSystem.h
        include/aether/platform/Platform.h
        include/aether/platform/Window.h
        src/Clock.cpp
        src/Event.cpp
        src/FileSystem.cpp
        src/sdl3/SdlPlatform.cpp
        src/sdl3/SdlPlatform.h
        src/sdl3/SdlWindow.cpp
        src/sdl3/SdlWindow.h
    PUBLIC_DEPS
        Aether::Core
    PRIVATE_DEPS
        SDL3::SDL3)
