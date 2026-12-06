cmake_minimum_required(VERSION 3.20)
project(ormcxx VERSION 0.1.0 LANGUAGES CXX)

string(COMPARE EQUAL "${CMAKE_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}" ORMCXX_IS_TOP_LEVEL)
set(_ormcxx_tests_default ${ORMCXX_IS_TOP_LEVEL})
if(DEFINED BUILD_TESTING AND NOT BUILD_TESTING)
    set(_ormcxx_tests_default OFF)
endif()

option(ORMCXX_BUILD_TESTS       "Build ormcxx unit tests" ${_ormcxx_tests_default})
option(ORMCXX_BUILD_EXAMPLES    "Build ormcxx examples" ${ORMCXX_IS_TOP_LEVEL})
option(ORMCXX_ENABLE_SQLITE3    "Enable SQLite3 backend and tests" ${ORMCXX_IS_TOP_LEVEL})
option(ORMCXX_ENABLE_MYSQL      "Enable MySQL/MariaDB backend and tests" OFF)
option(ORMCXX_ENABLE_POSTGRESQL "Enable PostgreSQL backend and tests" OFF)
option(ORMCXX_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(ORMCXX_WERROR            "Treat compiler warnings as errors in ormcxx dev targets" OFF)
option(ORMCXX_INSTALL           "Generate install target for ormcxx" ${ORMCXX_IS_TOP_LEVEL})

if(NOT TARGET refl::refl)
    if(ORMCXX_INSTALL)
        set(REFL_INSTALL ON CACHE BOOL "Generate install target for refl" FORCE)
    endif()
    add_subdirectory(third_party/refl)
endif()

add_library(ormcxx INTERFACE)
add_library(ormcxx::ormcxx ALIAS ormcxx)

target_include_directories(ormcxx INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(ormcxx INTERFACE refl::refl)
target_compile_features(ormcxx INTERFACE cxx_std_20)

if(MSVC)
    target_compile_options(ormcxx INTERFACE
        $<$<CXX_COMPILER_ID:MSVC>:/Zc:__cplusplus;/utf-8;/bigobj>
    )
endif()

if(ORMCXX_ENABLE_SQLITE3)
    find_package(SQLite3 REQUIRED)
    add_library(ormcxx_sqlite INTERFACE)
    add_library(ormcxx::sqlite ALIAS ormcxx_sqlite)
    target_link_libraries(ormcxx_sqlite INTERFACE ormcxx::ormcxx SQLite::SQLite3)
endif()

if(ORMCXX_ENABLE_MYSQL)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(ORMCXX_PC_MYSQL QUIET mysqlclient)
        if(NOT ORMCXX_PC_MYSQL_FOUND)
            pkg_check_modules(ORMCXX_PC_MYSQL QUIET libmariadb)
        endif()
    endif()
    find_path(ORMCXX_MYSQL_INCLUDE_DIR
        NAMES mysql.h mysql/mysql.h
        HINTS ${ORMCXX_PC_MYSQL_INCLUDE_DIRS}
        PATH_SUFFIXES mysql mariadb
    )
    find_library(ORMCXX_MYSQL_LIBRARY
        NAMES mysqlclient mariadb libmysql libmariadb
        HINTS ${ORMCXX_PC_MYSQL_LIBRARY_DIRS}
        PATH_SUFFIXES mysql mariadb
    )
    if(NOT ORMCXX_MYSQL_INCLUDE_DIR OR NOT ORMCXX_MYSQL_LIBRARY)
        message(FATAL_ERROR "MySQL/MariaDB development headers or library not found. Install libmysqlclient-dev / libmariadb-dev or set ORMCXX_MYSQL_INCLUDE_DIR & ORMCXX_MYSQL_LIBRARY.")
    endif()
    add_library(ormcxx_mysql INTERFACE)
    add_library(ormcxx::mysql ALIAS ormcxx_mysql)
    target_include_directories(ormcxx_mysql SYSTEM INTERFACE "${ORMCXX_MYSQL_INCLUDE_DIR}")
    target_link_libraries(ormcxx_mysql INTERFACE ormcxx::ormcxx "${ORMCXX_MYSQL_LIBRARY}")
endif()

if(ORMCXX_ENABLE_POSTGRESQL)
    find_package(PostgreSQL REQUIRED)
    add_library(ormcxx_postgresql INTERFACE)
    add_library(ormcxx::postgresql ALIAS ormcxx_postgresql)
    target_link_libraries(ormcxx_postgresql INTERFACE ormcxx::ormcxx PostgreSQL::PostgreSQL)
endif()

if(ORMCXX_INSTALL)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    install(TARGETS ormcxx EXPORT ormcxxTargets)
    install(DIRECTORY include/ormcxx DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    install(EXPORT ormcxxTargets
        FILE ormcxxTargets.cmake
        NAMESPACE ormcxx::
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/ormcxx"
    )

    configure_package_config_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ormcxxConfig.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/ormcxxConfig.cmake"
        INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/ormcxx"
    )
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/ormcxxConfigVersion.cmake"
        VERSION "${PROJECT_VERSION}"
        COMPATIBILITY SameMajorVersion
        ARCH_INDEPENDENT
    )
    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/ormcxxConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/ormcxxConfigVersion.cmake"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/ormcxx"
    )
endif()

if(NOT (ORMCXX_BUILD_TESTS OR ORMCXX_BUILD_EXAMPLES))
    return()
endif()

if(ORMCXX_IS_TOP_LEVEL AND NOT DEFINED CMAKE_CXX_EXTENSIONS)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()

add_library(ormcxx_dev INTERFACE)
target_link_libraries(ormcxx_dev INTERFACE ormcxx::ormcxx)

if(MSVC)
    target_compile_options(ormcxx_dev INTERFACE /W4)
    if(ORMCXX_WERROR)
        target_compile_options(ormcxx_dev INTERFACE /WX)
    endif()
    if(ORMCXX_ENABLE_SANITIZERS)
        message(WARNING "ORMCXX_ENABLE_SANITIZERS is only supported on GCC/Clang; ignoring on MSVC.")
    endif()
else()
    target_compile_options(ormcxx_dev INTERFACE -Wall -Wextra -Wpedantic)
    if(ORMCXX_WERROR)
        target_compile_options(ormcxx_dev INTERFACE -Werror)
    endif()
    if(ORMCXX_ENABLE_SANITIZERS)
        target_compile_options(ormcxx_dev INTERFACE -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
        target_link_options(ormcxx_dev INTERFACE -fsanitize=address,undefined)
    endif()
endif()

if(ORMCXX_BUILD_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)

    add_library(ormcxx_test INTERFACE)
    target_link_libraries(ormcxx_test INTERFACE ormcxx_dev Threads::Threads)
    target_include_directories(ormcxx_test SYSTEM INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/doctest")
    if(CMAKE_CXX_FLAGS MATCHES "(^|[ \t])(-fno-exceptions|/EHs-c?|/GX-)([ \t]|$)")
        target_compile_definitions(ormcxx_test INTERFACE DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS)
    endif()

    function(ormcxx_add_test name source)
        add_executable(${name} ${source})
        target_link_libraries(${name} PRIVATE ormcxx_test)
        foreach(extra_lib IN LISTS ARGN)
            target_link_libraries(${name} PRIVATE ${extra_lib})
        endforeach()
        add_test(NAME ${name} COMMAND ${name})
    endfunction()

    ormcxx_add_test(test_core_sql tests/test_core_sql.cpp)
    if(ORMCXX_ENABLE_SQLITE3)
        ormcxx_add_test(test_sqlite tests/test_sqlite.cpp ormcxx::sqlite)
    endif()
    if(ORMCXX_ENABLE_MYSQL)
        ormcxx_add_test(test_mysql tests/test_mysql.cpp ormcxx::mysql)
    endif()
    if(ORMCXX_ENABLE_POSTGRESQL)
        ormcxx_add_test(test_postgresql tests/test_postgresql.cpp ormcxx::postgresql)
    endif()
endif()

if(ORMCXX_BUILD_EXAMPLES AND ORMCXX_ENABLE_SQLITE3)
    add_executable(basic_usage examples/basic_usage.cpp)
    target_link_libraries(basic_usage PRIVATE ormcxx_dev ormcxx::sqlite Threads::Threads)
endif()
