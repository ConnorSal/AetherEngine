# Helpers that give every engine module, executable and test the same layout and settings.
#
#   aether_add_module(<Name> SOURCES ... [PUBLIC_DEPS ...] [PRIVATE_DEPS ...])
#       Static library AetherName with alias Aether::Name. Public headers live in
#       <module>/include/aether/<module>/ and are included as <aether/<module>/Header.h>.
#
#   aether_add_executable(<Name> SOURCES ... [DEPS ...] [FOLDER <ide folder>])
#       Executable that copies its runtime DLLs next to itself after each build. When the renderer is part
#       of the build it also gets the D3D12 Agility SDK runtime (in a D3D12\ subfolder) and the compiled
#       shaders (in shaders\).

function(aether_configure_target target folder)
    aether_set_compile_options(${target})
    set_target_properties(${target} PROPERTIES FOLDER "${folder}")
endfunction()

function(aether_add_module name)
    cmake_parse_arguments(ARG "" "" "SOURCES;PUBLIC_DEPS;PRIVATE_DEPS" ${ARGN})
    set(target Aether${name})
    add_library(${target} STATIC ${ARG_SOURCES})
    add_library(Aether::${name} ALIAS ${target})
    target_include_directories(${target}
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(${target} PUBLIC cxx_std_20)
    target_link_libraries(${target} PUBLIC ${ARG_PUBLIC_DEPS} PRIVATE ${ARG_PRIVATE_DEPS})
    aether_configure_target(${target} "Engine")
endfunction()

# Copies the DLLs an executable needs next to it. Every executable shares bin/, so several post-build steps
# may copy the same DLL at once: cmake/CopyRuntimeDlls.cmake skips files that are already in place and retries
# when another build step holds the file. The DLLs are joined with '*' (never in a path, and not special to
# cmd.exe the way '|' is).
function(aether_copy_runtime_dlls target)
    if(WIN32)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DAETHER_DLLS=$<JOIN:$<TARGET_RUNTIME_DLLS:${target}>,*>"
                "-DAETHER_DESTINATION=$<TARGET_FILE_DIR:${target}>"
                -P "${PROJECT_SOURCE_DIR}/cmake/CopyRuntimeDlls.cmake"
            VERBATIM)
    endif()
endfunction()

# Every executable lands in the same folder, so the shared runtime files (shaders, the D3D12 Agility SDK in
# D3D12\) are produced there once by their own targets; executables only depend on them.
function(aether_use_render_runtime target)
    foreach(dependency AetherShaders AetherD3D12Runtime)
        if(TARGET ${dependency})
            add_dependencies(${target} ${dependency})
        endif()
    endforeach()
endfunction()

function(aether_add_executable name)
    cmake_parse_arguments(ARG "" "FOLDER" "SOURCES;DEPS" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE ${ARG_DEPS})
    if(NOT ARG_FOLDER)
        set(ARG_FOLDER "Apps")
    endif()
    aether_configure_target(${name} "${ARG_FOLDER}")
    aether_copy_runtime_dlls(${name})
    aether_use_render_runtime(${name})
    if(MSVC)
        set_target_properties(${name} PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:${name}>")
    endif()
endfunction()
