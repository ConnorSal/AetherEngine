aether_add_module(Core
    SOURCES
        include/aether/core/Assert.h
        include/aether/core/Base.h
        include/aether/core/Handle.h
        include/aether/core/LinearAllocator.h
        include/aether/core/Log.h
        include/aether/core/LogSinks.h
        include/aether/core/Types.h
        include/aether/math/Common.h
        include/aether/math/Mat4.h
        include/aether/math/Math.h
        include/aether/math/Quat.h
        include/aether/math/Vec.h
        src/Assert.cpp
        src/Log.cpp
        src/LogSinks.cpp
        src/Mat4.cpp
        src/Quat.cpp)

# Compile-time floor for log calls. Trace and Debug compile away in Release.
target_compile_definitions(AetherCore PUBLIC
    $<IF:$<CONFIG:Release>,AE_LOG_COMPILE_LEVEL=2,AE_LOG_COMPILE_LEVEL=0>)
