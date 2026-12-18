# cmake -DAETHER_DLLS=<a.dll|b.dll|...> -DAETHER_DESTINATION=<folder> -P CopyRuntimeDlls.cmake
#
# Copies each DLL into the destination unless an identical file is already there. Parallel post-build steps of
# different executables copy the same DLLs into the shared bin/ folder, so a copy can find the file open in
# another step ("permission denied"): it waits and tries again, and is happy once the file there is identical.
if(NOT AETHER_DLLS)
    return()
endif()
string(REPLACE "|" ";" _dlls "${AETHER_DLLS}")
foreach(_dll IN LISTS _dlls)
    get_filename_component(_name "${_dll}" NAME)
    set(_target "${AETHER_DESTINATION}/${_name}")
    set(_done FALSE)
    foreach(_attempt RANGE 1 20)
        if(EXISTS "${_target}")
            # Not fatal when the file can't be read yet (another step is writing it): it just differs.
            execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files "${_dll}" "${_target}"
                RESULT_VARIABLE _different OUTPUT_QUIET ERROR_QUIET)
            if(_different EQUAL 0)
                set(_done TRUE)
                break()
            endif()
        endif()
        file(COPY_FILE "${_dll}" "${_target}" RESULT _result)
        if(_result EQUAL 0)
            set(_done TRUE)
            break()
        endif()
        execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 0.25)
    endforeach()
    if(NOT _done)
        message(FATAL_ERROR "Could not copy ${_dll} to ${AETHER_DESTINATION}: ${_result}")
    endif()
endforeach()
