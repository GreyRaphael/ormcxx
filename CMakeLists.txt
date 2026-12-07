cmake_minimum_required(VERSION 3.20)
project(ormcxx VERSION 0.3.0 LANGUAGES CXX)

# ==============================================================================
# Build Options
# ==============================================================================
string(COMPARE EQUAL "${CMAKE_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}" ORMCXX_IS_TOP_LEVEL)

option(ORMCXX_BUILD_TESTS       "Build ormcxx unit tests"                           ${ORMCXX_IS_TOP_LEVEL})
option(ORMCXX_BUILD_EXAMPLES    "Build ormcxx examples"                             ${ORMCXX_IS_TOP_LEVEL})
option(ORMCXX_ENABLE_SQLITE3    "Enable SQLite3 backend, tests, and examples"       ${ORMCXX_IS_TOP_LEVEL})
option(ORMCXX_ENABLE_MYSQL      "Enable MySQL/MariaDB backend and tests"            OFF)
option(ORMCXX_ENABLE_POSTGRESQL "Enable PostgreSQL backend and tests"               OFF)
option(ORMCXX_ENABLE_DUCKDB     "Enable DuckDB backend, tests, and examples"        OFF)
option(ORMCXX_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedSanitizer"    OFF)
option(ORMCXX_WERROR            "Treat compiler warnings as errors"                 OFF)
option(ORMCXX_INSTALL           "Generate install target for ormcxx"                ${ORMCXX_IS_TOP_LEVEL})

# ==============================================================================
# Core Header-Only Library (ormcxx::ormcxx)
# ==============================================================================
if(NOT TARGET refl::refl)
    add_subdirectory(third_party/refl)
endif()

include(GNUInstallDirs)

add_library(ormcxx INTERFACE)
add_library(ormcxx::ormcxx ALIAS ormcxx)
target_include_directories(ormcxx INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ormcxx INTERFACE $<BUILD_INTERFACE:refl::refl>)
target_compile_features(ormcxx INTERFACE cxx_std_20)
if(MSVC)
    target_compile_options(ormcxx INTERFACE $<$<CXX_COMPILER_ID:MSVC>:/Zc:__cplusplus;/utf-8;/bigobj>)
endif()

if(ORMCXX_INSTALL)
    include(CMakePackageConfigHelpers)

    install(TARGETS ormcxx EXPORT ormcxxTargets)
    install(DIRECTORY include/ormcxx DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    install(DIRECTORY third_party/refl/include/refl DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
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

# ==============================================================================
# Optional Database Backends
# ==============================================================================
function(ormcxx_define_backend_target target_name alias_name)
    cmake_parse_arguments(ARG "" "" "LIBS;SYSTEM_INCLUDES" ${ARGN})
    add_library(${target_name} INTERFACE)
    add_library(${alias_name} ALIAS ${target_name})
    if(ARG_SYSTEM_INCLUDES)
        target_include_directories(${target_name} SYSTEM INTERFACE ${ARG_SYSTEM_INCLUDES})
    endif()
    target_link_libraries(${target_name} INTERFACE ormcxx::ormcxx ${ARG_LIBS})
endfunction()

function(ormcxx_find_backend_deps prefix)
    cmake_parse_arguments(ARG "" "NOT_FOUND_MSG" "PKG_NAMES;HEADER_NAMES;LIB_NAMES;PATH_SUFFIXES" ${ARGN})
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        foreach(pkg IN LISTS ARG_PKG_NAMES)
            if(NOT ORMCXX_PC_${prefix}_FOUND)
                pkg_check_modules(ORMCXX_PC_${prefix} QUIET ${pkg})
            endif()
        endforeach()
    endif()

    find_path(ORMCXX_${prefix}_INC
        NAMES ${ARG_HEADER_NAMES}
        HINTS ${ORMCXX_PC_${prefix}_INCLUDE_DIRS}
        PATH_SUFFIXES ${ARG_PATH_SUFFIXES})
    find_library(ORMCXX_${prefix}_LIB
        NAMES ${ARG_LIB_NAMES}
        HINTS ${ORMCXX_PC_${prefix}_LIBRARY_DIRS}
        PATH_SUFFIXES ${ARG_PATH_SUFFIXES})

    if(NOT ORMCXX_${prefix}_INC OR NOT ORMCXX_${prefix}_LIB)
        message(FATAL_ERROR "${ARG_NOT_FOUND_MSG}")
    endif()
endfunction()

if(ORMCXX_ENABLE_SQLITE3)
    find_package(SQLite3 REQUIRED)
    ormcxx_define_backend_target(ormcxx_sqlite ormcxx::sqlite LIBS SQLite::SQLite3 ${CMAKE_DL_LIBS})
endif()

if(ORMCXX_ENABLE_MYSQL)
    ormcxx_find_backend_deps(MYSQL
        PKG_NAMES mysqlclient libmariadb
        HEADER_NAMES mysql.h mysql/mysql.h
        LIB_NAMES mysqlclient mariadb libmysql libmariadb
        PATH_SUFFIXES mysql mariadb
        NOT_FOUND_MSG "MySQL/MariaDB development package not found.")
    ormcxx_define_backend_target(ormcxx_mysql ormcxx::mysql
        SYSTEM_INCLUDES "${ORMCXX_MYSQL_INC}"
        LIBS "${ORMCXX_MYSQL_LIB}")
endif()

if(ORMCXX_ENABLE_POSTGRESQL)
    find_package(PostgreSQL REQUIRED)
    ormcxx_define_backend_target(ormcxx_postgresql ormcxx::postgresql LIBS PostgreSQL::PostgreSQL)
endif()

if(ORMCXX_ENABLE_DUCKDB)
    find_package(DuckDB QUIET)
    if(TARGET duckdb)
        ormcxx_define_backend_target(ormcxx_duckdb ormcxx::duckdb LIBS duckdb)
    elseif(TARGET duckdb_static)
        ormcxx_define_backend_target(ormcxx_duckdb ormcxx::duckdb LIBS duckdb_static)
    else()
        ormcxx_find_backend_deps(DUCKDB
            PKG_NAMES duckdb
            HEADER_NAMES duckdb.h duckdb/duckdb.h
            LIB_NAMES duckdb libduckdb
            PATH_SUFFIXES duckdb
            NOT_FOUND_MSG "DuckDB development package (duckdb.h / libduckdb) not found.")
        ormcxx_define_backend_target(ormcxx_duckdb ormcxx::duckdb
            SYSTEM_INCLUDES "${ORMCXX_DUCKDB_INC}"
            LIBS "${ORMCXX_DUCKDB_LIB}")
    endif()
endif()

# ==============================================================================
# Shared Target Configuration (Tests & Examples)
# ==============================================================================
if(ORMCXX_BUILD_TESTS OR ORMCXX_BUILD_EXAMPLES)
    find_package(Threads REQUIRED)
endif()

function(ormcxx_configure_target target)
    target_link_libraries(${target} PRIVATE ormcxx::ormcxx Threads::Threads ${ARGN})
    set_target_properties(${target} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /wd4714 $<$<BOOL:${ORMCXX_WERROR}>:/WX>)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic $<$<BOOL:${ORMCXX_WERROR}>:-Werror>)
        if(ORMCXX_ENABLE_SANITIZERS)
            target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
            target_link_options(${target} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
endfunction()

# ==============================================================================
# Unit Tests
# ==============================================================================
if(ORMCXX_BUILD_TESTS)
    enable_testing()

    function(ormcxx_add_test name source)
        add_executable(${name} ${source})
        ormcxx_configure_target(${name} ${ARGN})
        target_include_directories(${name} SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/doctest")
        if(CMAKE_CXX_FLAGS MATCHES "(^|[ \t])(-fno-exceptions|/EHs-c?|/GX-)([ \t]|$)")
            target_compile_definitions(${name} PRIVATE DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS)
        endif()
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
    if(ORMCXX_ENABLE_DUCKDB)
        ormcxx_add_test(test_duckdb tests/test_duckdb.cpp ormcxx::duckdb)
    endif()
endif()

# ==============================================================================
# Examples
# ==============================================================================
if(ORMCXX_BUILD_EXAMPLES)
    function(ormcxx_add_example name source)
        add_executable(${name} ${source})
        ormcxx_configure_target(${name} ${ARGN})
    endfunction()

    if(ORMCXX_ENABLE_SQLITE3)
        ormcxx_add_example(basic_usage            examples/basic_usage.cpp            ormcxx::sqlite)
        ormcxx_add_example(schema_and_types       examples/schema_and_types.cpp       ormcxx::sqlite)
        ormcxx_add_example(query_dsl_and_prepared examples/query_dsl_and_prepared.cpp ormcxx::sqlite)
        ormcxx_add_example(transactions_and_pool  examples/transactions_and_pool.cpp  ormcxx::sqlite)
    endif()
    if(ORMCXX_ENABLE_DUCKDB)
        ormcxx_add_example(duckdb_analytics       examples/duckdb_analytics.cpp       ormcxx::duckdb)
    endif()
endif()
