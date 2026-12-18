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

function(aether_copy_runtime_dlls target)
    if(WIN32)
        add_custom_command(TARGET ${target} POST_BUILD
            # 'cmake -E true' when there is nothing to copy: copy_if_different fails on an empty list.
            COMMAND ${CMAKE_COMMAND} -E
                $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:${target}>>,copy_if_different,true>
                $<TARGET_RUNTIME_DLLS:${target}> $<TARGET_FILE_DIR:${target}>
            COMMAND_EXPAND_LISTS
            VERBATIM)
    endif()
endfunction()

# Agility SDK: exports that point the D3D12 loader at <exe folder>/D3D12/, plus the DLLs to put there.
function(aether_use_d3d12_runtime target)
    if(NOT TARGET AetherRhi)
        return()
    endif()
    target_sources(${target} PRIVATE "${AETHER_AGILITY_EXPORTS}")
    target_include_directories(${target} SYSTEM PRIVATE ${AETHER_DIRECTX_HEADERS_INCLUDE})
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/D3D12"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AETHER_AGILITY_DLLS} "$<TARGET_FILE_DIR:${target}>/D3D12"
        VERBATIM)
endfunction()

function(aether_use_shaders target)
    if(NOT TARGET AetherShaders)
        return()
    endif()
    add_dependencies(${target} AetherShaders)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${AETHER_SHADER_OUTPUT_DIR}" "$<TARGET_FILE_DIR:${target}>/shaders"
        VERBATIM)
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
    aether_use_d3d12_runtime(${name})
    aether_use_shaders(${name})
    if(MSVC)
        set_target_properties(${name} PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:${name}>")
    endif()
endfunction()
