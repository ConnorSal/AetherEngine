# Build-time HLSL compilation with dxc (vcpkg port directx-dxc).
#
#   aether_add_shaders(<target> SOURCES a.hlsl b.hlsl ... [INCLUDES common.hlsli ...] [INCLUDE_DIRS dir ...])
#
# Shaders outside engine/render/shaders (the editor's) can include Common.hlsli: that folder is always on the
# include path.
# Every source is compiled twice, VSMain as vs_6_6 and PSMain as ps_6_6, into
# ${AETHER_SHADER_OUTPUT_DIR}/<Name>.vs.cso and <Name>.ps.cso, which is the shaders\ folder next to the
# executables (they all share one output folder). Debug builds keep debug info embedded for PIX and RenderDoc;
# other builds are optimized.
get_property(_aether_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(_aether_multi_config)
    set(AETHER_BIN_DIR "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
else()
    set(AETHER_BIN_DIR "${CMAKE_BINARY_DIR}/bin")
endif()
set(AETHER_SHADER_OUTPUT_DIR "${AETHER_BIN_DIR}/shaders")
set(AETHER_ENGINE_SHADER_DIR "${CMAKE_CURRENT_LIST_DIR}/../engine/render/shaders")
cmake_path(NORMAL_PATH AETHER_ENGINE_SHADER_DIR)

function(aether_add_shaders target)
    cmake_parse_arguments(ARG "" "" "SOURCES;INCLUDES;INCLUDE_DIRS" ${ARGN})
    if(NOT DIRECTX_DXC_TOOL)
        find_package(directx-dxc CONFIG REQUIRED)
    endif()

    set(includes)
    foreach(include ${ARG_INCLUDES})
        list(APPEND includes "${CMAKE_CURRENT_SOURCE_DIR}/${include}")
    endforeach()
    # Headers from the engine's shader folder that any shader may include.
    file(GLOB engine_includes "${AETHER_ENGINE_SHADER_DIR}/*.hlsli")
    list(APPEND includes ${engine_includes})
    set(include_flags -I "${AETHER_ENGINE_SHADER_DIR}")
    foreach(dir ${ARG_INCLUDE_DIRS})
        list(APPEND include_flags -I "${dir}")
    endforeach()

    set(outputs)
    foreach(source ${ARG_SOURCES})
        get_filename_component(name "${source}" NAME_WE)
        set(source_path "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
        get_filename_component(source_dir "${source_path}" DIRECTORY)
        foreach(stage vs ps)
            if(stage STREQUAL "vs")
                set(entry VSMain)
            else()
                set(entry PSMain)
            endif()
            set(output "${AETHER_SHADER_OUTPUT_DIR}/${name}.${stage}.cso")
            add_custom_command(
                OUTPUT "${output}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${AETHER_SHADER_OUTPUT_DIR}"
                COMMAND "${DIRECTX_DXC_TOOL}" -nologo -HV 2021 -WX -T ${stage}_6_6 -E ${entry}
                        "$<IF:$<CONFIG:Debug>,-Od;-Zi;-Qembed_debug,-O3>"
                        -I "${source_dir}" ${include_flags} -Fo "${output}" "${source_path}"
                DEPENDS "${source_path}" ${includes}
                COMMENT "Compiling ${source} (${entry}, ${stage}_6_6)"
                COMMAND_EXPAND_LISTS
                VERBATIM)
            list(APPEND outputs "${output}")
        endforeach()
    endforeach()

    add_custom_target(${target} ALL DEPENDS ${outputs} SOURCES ${ARG_SOURCES} ${ARG_INCLUDES})
    set_target_properties(${target} PROPERTIES FOLDER "Engine")
endfunction()
