# Compiler flags shared by every AetherEngine C++ target. Applied through aether_configure_target().

function(aether_set_compile_options target)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            /W4             # high warning level
            /permissive-    # standards conformance
            /utf-8          # source and execution charset
            /Zc:__cplusplus # report the real language version
            /Zc:preprocessor # conforming preprocessor (__VA_OPT__ etc.)
            /Zc:inline
            /EHsc
            /diagnostics:caret)
        if(AETHER_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
        target_compile_definitions(${target} PRIVATE
            NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor)
        if(AETHER_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()

    target_compile_definitions(${target} PUBLIC
        $<$<CONFIG:Debug>:AE_BUILD_DEBUG=1>
        $<$<CONFIG:RelWithDebInfo>:AE_BUILD_DEVELOPMENT=1>
        $<$<CONFIG:Release>:AE_BUILD_RELEASE=1>)
endfunction()
