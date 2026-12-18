# ufbx (FBX loading, MIT or public domain) is not in the vcpkg registry, so CMake downloads the two files of one
# release, checks their hashes and builds them as AetherUfbx. Set AETHER_UFBX_DIR to a folder that already holds
# ufbx.h and ufbx.c to skip the download (offline builds).
include_guard(GLOBAL)

set(AETHER_UFBX_VERSION "v0.25.0")
set(AETHER_UFBX_DIR "" CACHE PATH "Folder with ufbx.h and ufbx.c (empty: download ${AETHER_UFBX_VERSION})")

if(AETHER_UFBX_DIR)
    set(_ufbx_dir "${AETHER_UFBX_DIR}")
else()
    set(_ufbx_dir "${CMAKE_BINARY_DIR}/_deps/ufbx-${AETHER_UFBX_VERSION}")
    set(_ufbx_url "https://raw.githubusercontent.com/ufbx/ufbx/${AETHER_UFBX_VERSION}")
    foreach(_file_hash "ufbx.h;8143498efaf5d79b78366e1c5017cf6a43302b0d3f80837d051530571ba9ce65"
                       "ufbx.c;fec0fc4fc19b5448bda73107a55ad3a64f84a05db87137f00d1cb06e77216f97")
        list(GET _file_hash 0 _file)
        list(GET _file_hash 1 _hash)
        if(NOT EXISTS "${_ufbx_dir}/${_file}")
            message(STATUS "Downloading ufbx ${AETHER_UFBX_VERSION}: ${_file}")
            file(DOWNLOAD "${_ufbx_url}/${_file}" "${_ufbx_dir}/${_file}.part"
                EXPECTED_HASH SHA256=${_hash} STATUS _status TLS_VERIFY ON)
            list(GET _status 0 _code)
            if(NOT _code EQUAL 0)
                message(FATAL_ERROR "Could not download ${_ufbx_url}/${_file}: ${_status}\n"
                    "Check the internet connection, or download ufbx.h and ufbx.c of ufbx ${AETHER_UFBX_VERSION} "
                    "yourself and configure with -DAETHER_UFBX_DIR=<their folder>.")
            endif()
            file(RENAME "${_ufbx_dir}/${_file}.part" "${_ufbx_dir}/${_file}")
        endif()
    endforeach()
endif()

add_library(AetherUfbx STATIC "${_ufbx_dir}/ufbx.c" "${_ufbx_dir}/ufbx.h")
target_include_directories(AetherUfbx SYSTEM PUBLIC "${_ufbx_dir}")
set_target_properties(AetherUfbx PROPERTIES FOLDER "ThirdParty" LINKER_LANGUAGE C)
if(MSVC)
    target_compile_options(AetherUfbx PRIVATE /W0)
else()
    target_compile_options(AetherUfbx PRIVATE -w)
endif()
