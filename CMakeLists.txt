cmake_minimum_required(VERSION 3.16)
project(xmpp_sqlite VERSION 0.1.0 LANGUAGES C)
include(GNUInstallDirs)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(XS_WARNINGS "Enable compiler warnings" ON)
option(XS_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
if("${CMAKE_SOURCE_DIR}" STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}")
    set(XS_DEFAULT_BUILD_TESTS ON)
else()
    set(XS_DEFAULT_BUILD_TESTS OFF)
endif()
option(XS_BUILD_TESTS "Build the test suite" ${XS_DEFAULT_BUILD_TESTS})

function(xs_enable_warnings target)
    if(XS_WARNINGS)
        if(MSVC)
            target_compile_options(${target} PRIVATE /W4)
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
    endif()
    if(XS_WARNINGS_AS_ERRORS)
        if(MSVC)
            target_compile_options(${target} PRIVATE /WX)
        else()
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

if(NOT WIN32)
    find_package(Threads REQUIRED)
endif()

set_source_files_properties(third_party/sqlite/sqlite3.c PROPERTIES
    COMPILE_OPTIONS "$<$<C_COMPILER_ID:MSVC>:/w>;$<$<NOT:$<C_COMPILER_ID:MSVC>>:-w>")

add_library(xmpp_sqlite STATIC
    third_party/sqlite/sqlite3.c
    src/xs_platform.c
    src/xs_path.c
    src/xs_db.c
    src/xs_pool.c
    src/xs_util.c)
target_include_directories(xmpp_sqlite PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_include_directories(xmpp_sqlite PRIVATE src)
target_compile_definitions(xmpp_sqlite PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_DQS=0
    SQLITE_DEFAULT_FOREIGN_KEYS=1)
if(NOT WIN32)
    target_compile_definitions(xmpp_sqlite PRIVATE
        SQLITE_DEFAULT_FILE_PERMISSIONS=0600)
    target_link_libraries(xmpp_sqlite PRIVATE Threads::Threads)
endif()
xs_enable_warnings(xmpp_sqlite)

install(TARGETS xmpp_sqlite ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES include/xmpp_sqlite.h third_party/sqlite/sqlite3.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

if(XS_BUILD_TESTS)
    enable_testing()
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test-tmp")

    add_executable(test_open tests/test_open.c tests/test_util.c)
    target_link_libraries(test_open PRIVATE xmpp_sqlite)
    target_include_directories(test_open PRIVATE tests)
    target_compile_definitions(test_open PRIVATE
        XS_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/test-tmp")
    if(NOT WIN32)
        target_link_libraries(test_open PRIVATE Threads::Threads)
    endif()
    add_test(NAME xs_open COMMAND test_open)
    xs_enable_warnings(test_open)

    add_executable(test_pool tests/test_pool.c tests/test_util.c)
    target_link_libraries(test_pool PRIVATE xmpp_sqlite)
    target_include_directories(test_pool PRIVATE tests)
    target_compile_definitions(test_pool PRIVATE
        XS_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/test-tmp")
    if(NOT WIN32)
        target_link_libraries(test_pool PRIVATE Threads::Threads)
    endif()
    add_test(NAME xs_pool COMMAND test_pool)
    xs_enable_warnings(test_pool)

    add_executable(test_helpers tests/test_helpers.c tests/test_util.c)
    target_link_libraries(test_helpers PRIVATE xmpp_sqlite)
    target_include_directories(test_helpers PRIVATE tests)
    target_compile_definitions(test_helpers PRIVATE
        XS_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/test-tmp")
    if(NOT WIN32)
        target_link_libraries(test_helpers PRIVATE Threads::Threads)
    endif()
    add_test(NAME xs_helpers COMMAND test_helpers)
    xs_enable_warnings(test_helpers)

    add_executable(test_concurrency tests/test_concurrency.c tests/test_util.c)
    target_link_libraries(test_concurrency PRIVATE xmpp_sqlite)
    target_include_directories(test_concurrency PRIVATE tests)
    target_compile_definitions(test_concurrency PRIVATE
        XS_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/test-tmp")
    if(NOT WIN32)
        target_link_libraries(test_concurrency PRIVATE Threads::Threads)
    endif()
    add_test(NAME xs_concurrency COMMAND test_concurrency)
    xs_enable_warnings(test_concurrency)
endif()
