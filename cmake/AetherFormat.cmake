# clang-format integration: 'cmake --build --preset <p> --target format' rewrites sources in place,
# '--target format-check' fails if any file is not formatted.
find_program(AETHER_CLANG_FORMAT NAMES clang-format)

if(AETHER_CLANG_FORMAT)
    file(GLOB_RECURSE AETHER_FORMAT_SOURCES CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/engine/*.h" "${PROJECT_SOURCE_DIR}/engine/*.cpp"
        "${PROJECT_SOURCE_DIR}/editor/*.h" "${PROJECT_SOURCE_DIR}/editor/*.cpp"
        "${PROJECT_SOURCE_DIR}/samples/*.h" "${PROJECT_SOURCE_DIR}/samples/*.cpp"
        "${PROJECT_SOURCE_DIR}/tests/*.h" "${PROJECT_SOURCE_DIR}/tests/*.cpp")

    add_custom_target(format
        COMMAND ${AETHER_CLANG_FORMAT} -i --style=file ${AETHER_FORMAT_SOURCES}
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        COMMENT "Formatting sources with clang-format"
        VERBATIM)

    add_custom_target(format-check
        COMMAND ${AETHER_CLANG_FORMAT} --dry-run --Werror --style=file ${AETHER_FORMAT_SOURCES}
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        COMMENT "Checking formatting with clang-format"
        VERBATIM)

    set_target_properties(format format-check PROPERTIES FOLDER "Tools")
else()
    message(STATUS "clang-format not found: the 'format' and 'format-check' targets are unavailable")
endif()
