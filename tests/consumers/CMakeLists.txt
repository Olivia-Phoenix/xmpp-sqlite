cmake_minimum_required(VERSION 3.16)
project(xs_consumers LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

foreach(dir_var
        XMPP_SQLITE_DIR
        XMPP_AUTH_DIR
        XMPP_PERSISTENCE_DIR
        XMPP_I18N_DIR
        XMPP_CRYPTO_DIR
        OP_HASHTABLE_DIR)
    set(${dir_var} "${${dir_var}}" CACHE PATH
        "Path to the ${dir_var} source tree")
    if("${${dir_var}}" STREQUAL "" OR NOT IS_DIRECTORY "${${dir_var}}")
        message(FATAL_ERROR
            "${dir_var} must be set to an existing source tree")
    endif()
endforeach()

if(NOT WIN32)
    find_package(Threads REQUIRED)
endif()

set(XMP_BUILD_TESTS OFF)
set(XA_BUILD_TESTS OFF)
add_subdirectory("${XMPP_PERSISTENCE_DIR}"
    "${CMAKE_BINARY_DIR}/xmpp-persistence")
add_subdirectory("${XMPP_AUTH_DIR}"
    "${CMAKE_BINARY_DIR}/xmpp-auth")

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tmp")

enable_testing()

add_executable(test_consumers test_consumers.c)
target_link_libraries(test_consumers PRIVATE
    xmpp_auth xmpp_persistence xmpp_sqlite)
if(NOT WIN32)
    target_link_libraries(test_consumers PRIVATE Threads::Threads)
endif()
target_compile_definitions(test_consumers PRIVATE
    XS_CONSUMERS_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/tmp")
if(MSVC)
    target_compile_options(test_consumers PRIVATE /W4)
    target_compile_definitions(test_consumers PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(test_consumers PRIVATE
        -Wall -Wextra -Wpedantic)
endif()
if(XS_WARNINGS_AS_ERRORS)
    if(MSVC)
        target_compile_options(test_consumers PRIVATE /WX)
    else()
        target_compile_options(test_consumers PRIVATE -Werror)
    endif()
endif()
add_test(NAME xs_consumers COMMAND test_consumers)
