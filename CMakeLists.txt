cmake_minimum_required(VERSION 3.20)

project(file_upload_server VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(FILE_SERVER_BOOST_PREFIX "${CMAKE_SOURCE_DIR}/third_party/boost"
    CACHE PATH "Prefix where scripts/download_deps.sh extracts Boost")

find_package(Threads REQUIRED)

set(FILE_SERVER_BOOST_INCLUDE "")
set(FILE_SERVER_BOOST_LIB_DIR "")

if(EXISTS "${FILE_SERVER_BOOST_PREFIX}/usr/include/boost/beast/http.hpp")
  set(FILE_SERVER_BOOST_INCLUDE "${FILE_SERVER_BOOST_PREFIX}/usr/include")
  file(GLOB FILE_SERVER_BOOST_LIB_CANDIDATES "${FILE_SERVER_BOOST_PREFIX}/usr/lib/*-linux-gnu")
  list(LENGTH FILE_SERVER_BOOST_LIB_CANDIDATES FILE_SERVER_BOOST_LIB_COUNT)
  if(FILE_SERVER_BOOST_LIB_COUNT EQUAL 0)
    message(FATAL_ERROR "Boost libraries were not found under ${FILE_SERVER_BOOST_PREFIX}")
  endif()
  list(GET FILE_SERVER_BOOST_LIB_CANDIDATES 0 FILE_SERVER_BOOST_LIB_DIR)
elseif(EXISTS "${FILE_SERVER_BOOST_PREFIX}/include/boost/beast/http.hpp")
  set(FILE_SERVER_BOOST_INCLUDE "${FILE_SERVER_BOOST_PREFIX}/include")
  if(EXISTS "${FILE_SERVER_BOOST_PREFIX}/lib")
    set(FILE_SERVER_BOOST_LIB_DIR "${FILE_SERVER_BOOST_PREFIX}/lib")
  elseif(EXISTS "${FILE_SERVER_BOOST_PREFIX}/lib64")
    set(FILE_SERVER_BOOST_LIB_DIR "${FILE_SERVER_BOOST_PREFIX}/lib64")
  else()
    message(FATAL_ERROR "Boost libraries were not found under ${FILE_SERVER_BOOST_PREFIX}")
  endif()
elseif(EXISTS "/usr/include/boost/beast/http.hpp" AND EXISTS "/usr/include/boost/json.hpp")
  set(FILE_SERVER_BOOST_INCLUDE "/usr/include")
else()
  message(FATAL_ERROR
    "Boost.Beast and Boost.JSON were not found. Run ./setup.sh to download them and compile.")
endif()

set(_file_server_saved_suffixes ${CMAKE_FIND_LIBRARY_SUFFIXES})

macro(file_server_find_boost out_var name)
  unset(${out_var} CACHE)
  set(CMAKE_FIND_LIBRARY_SUFFIXES ".a")
  if(FILE_SERVER_BOOST_LIB_DIR)
    find_library(${out_var} NAMES ${name}
      PATHS "${FILE_SERVER_BOOST_LIB_DIR}" NO_DEFAULT_PATH)
  else()
    find_library(${out_var} NAMES ${name})
  endif()
  if(NOT ${out_var})
    unset(${out_var} CACHE)
    set(CMAKE_FIND_LIBRARY_SUFFIXES ".so" ".dylib")
    if(FILE_SERVER_BOOST_LIB_DIR)
      find_library(${out_var} NAMES ${name}
        PATHS "${FILE_SERVER_BOOST_LIB_DIR}" NO_DEFAULT_PATH REQUIRED)
    else()
      find_library(${out_var} NAMES ${name} REQUIRED)
    endif()
  endif()
endmacro()

file_server_find_boost(FILE_SERVER_BOOST_JSON boost_json)
file_server_find_boost(FILE_SERVER_BOOST_CONTAINER boost_container)
file_server_find_boost(FILE_SERVER_BOOST_SYSTEM boost_system)
set(CMAKE_FIND_LIBRARY_SUFFIXES ${_file_server_saved_suffixes})

add_executable(file_upload_server
  src/main.cpp
  src/log.cpp
  src/config/app_config.cpp
  src/service/file_service.cpp
  src/http/responses.cpp
  src/http/router.cpp
  src/http/http_server.cpp
  src/api/files_controller.cpp
)

target_include_directories(file_upload_server PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_include_directories(file_upload_server SYSTEM PRIVATE "${FILE_SERVER_BOOST_INCLUDE}")
target_compile_features(file_upload_server PRIVATE cxx_std_20)
target_compile_options(file_upload_server PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(file_upload_server PRIVATE
  "${FILE_SERVER_BOOST_JSON}"
  "${FILE_SERVER_BOOST_CONTAINER}"
  "${FILE_SERVER_BOOST_SYSTEM}"
  Threads::Threads
  ${CMAKE_DL_LIBS}
)

set_target_properties(file_upload_server PROPERTIES
  OUTPUT_NAME file_upload_server
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

message(STATUS "Boost headers: ${FILE_SERVER_BOOST_INCLUDE}")
message(STATUS "Boost.JSON: ${FILE_SERVER_BOOST_JSON}")
