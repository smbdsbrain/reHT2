# Some localized cl versions emit UTF-8 for /showIncludes even when the
# console uses a legacy code page. A misdecoded prefix leaves Ninja with
# zero dependencies. Probe the actual bytes for this optional build only.
if(MSVC AND CMAKE_GENERATOR STREQUAL "Ninja")
    execute_process(COMMAND "${CMAKE_MAKE_PROGRAM}" -t wincodepage OUTPUT_VARIABLE page)
    if(page MATCHES "UTF-8")
        set(probe "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/AtomicIncludes")
        file(MAKE_DIRECTORY "${probe}")
        file(WRITE "${probe}/atomic.hpp" "\n")
        file(WRITE "${probe}/atomic.cpp" "#include \"atomic.hpp\"\n")
        execute_process(COMMAND "${CMAKE_CXX_COMPILER}" /nologo /showIncludes /Zs atomic.cpp
                        WORKING_DIRECTORY "${probe}" OUTPUT_VARIABLE output
                        COMMAND_ERROR_IS_FATAL ANY ENCODING NONE)
        if(output MATCHES "(^|\n)([^\r\n]+: +)([A-Za-z]:|[.])?[/\\\\][^\r\n]*atomic[.]hpp")
            set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CMAKE_MATCH_2}")
        else()
            message(FATAL_ERROR "Cannot detect compiler header dependencies for the atomic build")
        endif()
    endif()
endif()
