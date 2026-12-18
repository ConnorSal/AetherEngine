# The .NET 10 SDK for C# scripting (spec: CoreCLR hosted through nethost/hostfxr, scripts built with
# 'dotnet build').
#
#   AETHER_DOTNET          the dotnet executable
#   AetherNetHost          imported target for nethost (header, import library and DLL). It comes from the
#                          SDK's own app host pack (packs/Microsoft.NETCore.App.Host.<rid>), so it always
#                          matches the installed .NET.
#
#   aether_add_dotnet_build(<target> PROJECT <csproj> [OUTPUT <dir>] [PROPERTIES <name=value>...]
#                           [DEPENDS <targets>...])
#       A target that runs 'dotnet build' on the project every build (dotnet's own incremental build makes
#       that cheap). Debug builds C# in Debug, every other configuration in Release.

set(AETHER_DOTNET_HELP
    "C# scripting needs the .NET 10 SDK. Install it with\n"
    "  winget install Microsoft.DotNet.SDK.10\n"
    "or the installer from https://dotnet.microsoft.com/download/dotnet/10.0, then open a new terminal and "
    "configure again. To build without scripting, configure with -DAETHER_BUILD_SCRIPTING=OFF.")

find_program(AETHER_DOTNET NAMES dotnet)
if(NOT AETHER_DOTNET)
    message(FATAL_ERROR "The 'dotnet' command was not found.\n" ${AETHER_DOTNET_HELP})
endif()

execute_process(COMMAND "${AETHER_DOTNET}" --version
    OUTPUT_VARIABLE AETHER_DOTNET_VERSION
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE _aether_dotnet_result
    ERROR_QUIET)
if(NOT _aether_dotnet_result EQUAL 0 OR AETHER_DOTNET_VERSION VERSION_LESS 10.0)
    message(FATAL_ERROR "Found dotnet at ${AETHER_DOTNET} but no .NET 10 SDK (dotnet --version says "
        "'${AETHER_DOTNET_VERSION}').\n" ${AETHER_DOTNET_HELP})
endif()

# nethost lives in the SDK's app host pack: <dotnet root>/packs/Microsoft.NETCore.App.Host.<rid>/<version>/
# runtimes/<rid>/native. Take the newest 10.x pack for this machine's architecture.
file(REAL_PATH "${AETHER_DOTNET}" _aether_dotnet_real)
get_filename_component(AETHER_DOTNET_ROOT "${_aether_dotnet_real}" DIRECTORY)
file(GLOB _aether_nethost_headers
    "${AETHER_DOTNET_ROOT}/packs/Microsoft.NETCore.App.Host.*/10.*/runtimes/*/native/nethost.h")
list(FILTER _aether_nethost_headers INCLUDE REGEX "x64/native/nethost.h$")
list(SORT _aether_nethost_headers COMPARE NATURAL ORDER DESCENDING)
list(LENGTH _aether_nethost_headers _aether_nethost_count)
if(_aether_nethost_count EQUAL 0)
    message(FATAL_ERROR "The .NET SDK at ${AETHER_DOTNET_ROOT} has no x64 app host pack with nethost "
        "(looked for packs/Microsoft.NETCore.App.Host.*/10.*/runtimes/*/native/nethost.h).\n" ${AETHER_DOTNET_HELP})
endif()
list(GET _aether_nethost_headers 0 _aether_nethost_header)
get_filename_component(AETHER_NETHOST_DIR "${_aether_nethost_header}" DIRECTORY)
message(STATUS ".NET SDK ${AETHER_DOTNET_VERSION}; nethost from ${AETHER_NETHOST_DIR}")

add_library(AetherNetHost SHARED IMPORTED GLOBAL)
if(WIN32)
    set_target_properties(AetherNetHost PROPERTIES
        IMPORTED_LOCATION "${AETHER_NETHOST_DIR}/nethost.dll"
        IMPORTED_IMPLIB "${AETHER_NETHOST_DIR}/nethost.lib")
else()
    set_target_properties(AetherNetHost PROPERTIES
        IMPORTED_LOCATION "${AETHER_NETHOST_DIR}/libnethost.so"
        IMPORTED_NO_SONAME ON)
endif()
set_target_properties(AetherNetHost PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${AETHER_NETHOST_DIR}")

function(aether_add_dotnet_build name)
    cmake_parse_arguments(ARG "" "PROJECT;OUTPUT" "PROPERTIES;DEPENDS" ${ARGN})
    set(arguments build "${ARG_PROJECT}"
        --configuration $<IF:$<CONFIG:Debug>,Debug,Release>
        --nologo -v:minimal
        "-p:AetherBinDir=${CMAKE_BINARY_DIR}/bin/")
    if(ARG_OUTPUT)
        list(APPEND arguments --output "${ARG_OUTPUT}")
    endif()
    foreach(property IN LISTS ARG_PROPERTIES)
        list(APPEND arguments "-p:${property}")
    endforeach()
    add_custom_target(${name} ALL
        COMMAND ${CMAKE_COMMAND} -E env DOTNET_NOLOGO=1 DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_SKIP_FIRST_TIME_EXPERIENCE=1
            "${AETHER_DOTNET}" ${arguments}
        COMMENT "dotnet build ${ARG_PROJECT}"
        VERBATIM)
    set_target_properties(${name} PROPERTIES FOLDER "Scripting")
    if(ARG_DEPENDS)
        add_dependencies(${name} ${ARG_DEPENDS})
    endif()
endfunction()
