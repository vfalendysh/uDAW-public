cmake_minimum_required(VERSION 3.22)
if(DEFINED ENV{UDAW_PROJECT_EXCHANGE_PYTHON} AND NOT "$ENV{UDAW_PROJECT_EXCHANGE_PYTHON}" STREQUAL "")
    set(interpreter "$ENV{UDAW_PROJECT_EXCHANGE_PYTHON}")
else()
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
    set(interpreter "${Python3_EXECUTABLE}")
endif()
execute_process(COMMAND "${interpreter}" -X utf8 "${CMAKE_CURRENT_LIST_DIR}/check-translation-coverage.py"
    COMMAND_ERROR_IS_FATAL ANY)
