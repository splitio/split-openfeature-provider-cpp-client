cmake_minimum_required(VERSION 3.24)
project(split-openfeature-provider-cpp-client VERSION 0.1.0 LANGUAGES CXX)

# C++17 is the minimum; a consumer building as C++20 (for example GCC 11 with -DCMAKE_CXX_STANDARD=20) keeps it.
if(NOT DEFINED CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(OPENFEATURE_VERSION "" CACHE STRING "Version of the installed OpenFeature C++ SDK")

option(SPLIT_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(SPLIT_FETCH_DEPENDENCIES "Fetch pinned nlohmann_json when unavailable" ON)

find_package(split-commons 0.1...<0.2 CONFIG REQUIRED)
find_package(split-client-side 0.1...<0.2 CONFIG REQUIRED)
find_package(absl 20250814 CONFIG REQUIRED)
if(absl_VERSION VERSION_GREATER_EQUAL "20250815")
    message(FATAL_ERROR "Abseil ${absl_VERSION} is unsupported; the 20250814 package line is required")
endif()
find_package(Threads REQUIRED)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
find_package(OpenFeature 0.1.5...<0.2 REQUIRED)

include(FetchContent)
find_package(nlohmann_json 3.11 CONFIG QUIET)
if(NOT nlohmann_json_FOUND)
    if(NOT SPLIT_FETCH_DEPENDENCIES)
        message(FATAL_ERROR "nlohmann_json was not found and SPLIT_FETCH_DEPENDENCIES is OFF")
    endif()
    set(JSON_Install OFF CACHE INTERNAL "")
    set(JSON_BuildTests OFF CACHE INTERNAL "")
    FetchContent_Declare(nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
        URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(nlohmann_json)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(split_openfeature_client src/provider.cpp)
add_library(split::openfeature_client ALIAS split_openfeature_client)
set_target_properties(split_openfeature_client PROPERTIES EXPORT_NAME openfeature_client)
target_compile_features(split_openfeature_client PUBLIC cxx_std_17)
target_include_directories(split_openfeature_client PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(split_openfeature_client
    PUBLIC split::commons split::client_side openfeature::sdk
    PRIVATE $<BUILD_INTERFACE:nlohmann_json::nlohmann_json>)
if(MSVC)
    target_compile_options(split_openfeature_client PRIVATE /W4 /utf-8)
    if(SPLIT_WARNINGS_AS_ERRORS)
        target_compile_options(split_openfeature_client PRIVATE /WX)
    endif()
else()
    target_compile_options(split_openfeature_client PRIVATE -Wall -Wextra -Wpedantic)
    if(SPLIT_WARNINGS_AS_ERRORS)
        target_compile_options(split_openfeature_client PRIVATE -Werror)
    endif()
endif()

set(SPLIT_OPENFEATURE_CLIENT_PACKAGE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/split-openfeature-client")
install(TARGETS split_openfeature_client
    EXPORT split-openfeature-client-targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT openfeature_client
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT openfeature_client
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT openfeature_client)
install(DIRECTORY include/split/openfeature
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/split COMPONENT openfeature_client)
install(FILES LICENSE THIRD-PARTY.txt CHANGELOG.md
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/split-openfeature-client COMPONENT openfeature_client)
configure_package_config_file(
    cmake/split-openfeature-client-config.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/split-openfeature-client-config.cmake"
    INSTALL_DESTINATION "${SPLIT_OPENFEATURE_CLIENT_PACKAGE_DIR}")
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/split-openfeature-client-config-version.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
install(EXPORT split-openfeature-client-targets
    FILE split-openfeature-client-targets.cmake NAMESPACE split::
    DESTINATION "${SPLIT_OPENFEATURE_CLIENT_PACKAGE_DIR}" COMPONENT openfeature_client)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/split-openfeature-client-config.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/split-openfeature-client-config-version.cmake"
    cmake/FindOpenFeature.cmake
    DESTINATION "${SPLIT_OPENFEATURE_CLIENT_PACKAGE_DIR}" COMPONENT openfeature_client)

include(CTest)
if(BUILD_TESTING AND NOT WIN32)
    add_executable(split_openfeature_client_tests tests/provider_test.cpp tests/mock_server.cpp)
    target_include_directories(split_openfeature_client_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(split_openfeature_client_tests
        PRIVATE split::openfeature_client nlohmann_json::nlohmann_json Threads::Threads)
    add_test(NAME split_openfeature_client_tests COMMAND split_openfeature_client_tests)
endif()
