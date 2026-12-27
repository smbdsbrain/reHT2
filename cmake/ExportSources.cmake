# CPack runs install scripts for binary packages too. Keep their install rules intact.
if(CPACK_INSTALL_CMAKE_PROJECTS)
    return()
endif()

get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT EXISTS "${root}/.git")
    message(FATAL_ERROR "To make a source package from HEAD, run CPack in a reHT2 Git checkout.")
endif()
find_program(git_program git REQUIRED)
message(STATUS "Packaging committed reHT2 sources from HEAD")
set(snapshot "${CMAKE_INSTALL_PREFIX}/reht2-source.tar")
execute_process(
    COMMAND "${git_program}" -C "${root}" archive --format=tar "--output=${snapshot}" HEAD
    COMMAND_ERROR_IS_FATAL ANY)
file(ARCHIVE_EXTRACT INPUT "${snapshot}" DESTINATION "${CMAKE_INSTALL_PREFIX}")
file(REMOVE "${snapshot}")
