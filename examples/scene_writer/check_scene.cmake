file(REMOVE "${OUTPUT}" "${DISPLAY}")
execute_process(COMMAND "${WRITER}" "${FORMAT}" "${OUTPUT}" --svg "${DISPLAY}"
    RESULT_VARIABLE result
    TIMEOUT 15)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Writing ${FORMAT} failed with result ${result}")
endif()

file(SIZE "${OUTPUT}" length)
if(length LESS 128)
    message(FATAL_ERROR "${OUTPUT} is too small to contain the scene")
endif()
if(BINARY)
    file(READ "${OUTPUT}" header LIMIT 32 HEX)
else()
    file(READ "${OUTPUT}" header LIMIT 32)
endif()
if(NOT header MATCHES "${SIGNATURE}")
    message(FATAL_ERROR "Expected a ${FORMAT} signature, got [${header}]")
endif()

function(check_harbor path)
    file(READ "${path}" image)
    string(REGEX MATCH "<path d=\"M([0-9.]+) ([0-9.]+) L([0-9.]+) ([0-9.]+)\""
        horizon "${image}")
    if(NOT horizon OR
            CMAKE_MATCH_1 LESS 62.4 OR CMAKE_MATCH_1 GREATER 62.6 OR
            CMAKE_MATCH_2 LESS 312.4 OR CMAKE_MATCH_2 GREATER 312.6 OR
            CMAKE_MATCH_3 LESS 437.4 OR CMAKE_MATCH_3 GREATER 437.6 OR
            CMAKE_MATCH_4 LESS 312.4 OR CMAKE_MATCH_4 GREATER 312.6)
        message(FATAL_ERROR "${path} has an unexpected horizon [${horizon}]")
    endif()
    if(NOT image MATCHES "stroke=\"#408080\"" OR NOT image MATCHES "fill=\"#004080\"")
        message(FATAL_ERROR "${path} does not have the expected horizon and hull colors")
    endif()
endfunction()

check_harbor("${DISPLAY}")

if(FORMAT STREQUAL "svg")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${OUTPUT}" "${DISPLAY}"
        RESULT_VARIABLE comparison)
    if(NOT comparison STREQUAL "0")
        message(FATAL_ERROR "The two active SVG workstations produced different scenes")
    endif()
endif()

if(REPLAY)
    set(replayed "${DISPLAY}.replayed.svg")
    file(REMOVE "${replayed}")
    execute_process(COMMAND "${VIEWER}" "${FORMAT}" "${OUTPUT}" --svg "${replayed}"
        RESULT_VARIABLE result
        TIMEOUT 15)
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "Replaying ${FORMAT} failed with result ${result}")
    endif()
    check_harbor("${replayed}")
endif()
