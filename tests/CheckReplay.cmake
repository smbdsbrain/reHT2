cmake_minimum_required(VERSION 3.21)

# Check both streams and the exact status, including failures under sanitizers.
execute_process(COMMAND ${RUNNER} "${PROGRAM}" ${ARGS}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE TIMEOUT 15)
set(expected_out "")
set(expected_err "")
if(STATUS EQUAL 0)
    set(expected_out "${EXPECTED}")
else()
    set(expected_err "${EXPECTED}")
endif()
if(NOT result STREQUAL STATUS OR NOT out STREQUAL expected_out OR NOT err STREQUAL expected_err)
    message(FATAL_ERROR "Expected exit ${STATUS} and '${EXPECTED}', got ${result}, stdout='${out}', stderr='${err}'")
endif()
