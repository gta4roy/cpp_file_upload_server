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
set(FILE_SERVER_SYSDEPS_PREFIX "${CMAKE_SOURCE_DIR}/third_party/sysdeps"
    CACHE PATH "Prefix where scripts/download_deps.sh extracts SQLite and OpenSSL")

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

set(FILE_SERVER_SYS_INCLUDE "")
set(FILE_SERVER_SYS_ARCH_INCLUDE "")
set(FILE_SERVER_SYS_LIB_DIR "")
if(EXISTS "${FILE_SERVER_SYSDEPS_PREFIX}/usr/include/sqlite3.h"
   AND EXISTS "${FILE_SERVER_SYSDEPS_PREFIX}/usr/include/openssl/evp.h")
  set(FILE_SERVER_SYS_INCLUDE "${FILE_SERVER_SYSDEPS_PREFIX}/usr/include")
  file(GLOB FILE_SERVER_SYS_ARCH_CANDIDATES
    "${FILE_SERVER_SYSDEPS_PREFIX}/usr/include/*-linux-gnu")
  list(LENGTH FILE_SERVER_SYS_ARCH_CANDIDATES FILE_SERVER_SYS_ARCH_COUNT)
  if(FILE_SERVER_SYS_ARCH_COUNT GREATER 0)
    list(GET FILE_SERVER_SYS_ARCH_CANDIDATES 0 FILE_SERVER_SYS_ARCH_INCLUDE)
  endif()
  file(GLOB FILE_SERVER_SYS_LIB_CANDIDATES
    "${FILE_SERVER_SYSDEPS_PREFIX}/usr/lib/*-linux-gnu")
  list(LENGTH FILE_SERVER_SYS_LIB_CANDIDATES FILE_SERVER_SYS_LIB_COUNT)
  if(FILE_SERVER_SYS_LIB_COUNT EQUAL 0)
    message(FATAL_ERROR "SQLite/OpenSSL libraries were not found under ${FILE_SERVER_SYSDEPS_PREFIX}")
  endif()
  list(GET FILE_SERVER_SYS_LIB_CANDIDATES 0 FILE_SERVER_SYS_LIB_DIR)
elseif(EXISTS "/usr/include/sqlite3.h" AND EXISTS "/usr/include/openssl/evp.h")
  set(FILE_SERVER_SYS_INCLUDE "/usr/include")
else()
  message(FATAL_ERROR
    "SQLite and OpenSSL were not found. Run ./setup.sh to download them and compile.")
endif()

set(_file_server_saved_suffixes ${CMAKE_FIND_LIBRARY_SUFFIXES})

function(file_server_find_lib out_var name)
  set(_search_path "")
  if(ARGC GREATER 2)
    set(_search_path "${ARGV2}")
  endif()

  unset(${out_var} CACHE)
  set(CMAKE_FIND_LIBRARY_SUFFIXES ".a")
  if(_search_path)
    find_library(${out_var} NAMES ${name} PATHS "${_search_path}" NO_DEFAULT_PATH)
  else()
    find_library(${out_var} NAMES ${name})
  endif()

  if(NOT ${out_var})
    unset(${out_var} CACHE)
    set(CMAKE_FIND_LIBRARY_SUFFIXES ".so" ".dylib")
    if(_search_path)
      find_library(${out_var} NAMES ${name} PATHS "${_search_path}" NO_DEFAULT_PATH REQUIRED)
    else()
      find_library(${out_var} NAMES ${name} REQUIRED)
    endif()
  endif()

  set(${out_var} "${${out_var}}" PARENT_SCOPE)
  set(CMAKE_FIND_LIBRARY_SUFFIXES "${_file_server_saved_suffixes}" PARENT_SCOPE)
endfunction()

if(FILE_SERVER_BOOST_LIB_DIR)
  file_server_find_lib(FILE_SERVER_BOOST_JSON boost_json "${FILE_SERVER_BOOST_LIB_DIR}")
  file_server_find_lib(FILE_SERVER_BOOST_CONTAINER boost_container "${FILE_SERVER_BOOST_LIB_DIR}")
  file_server_find_lib(FILE_SERVER_BOOST_SYSTEM boost_system "${FILE_SERVER_BOOST_LIB_DIR}")
else()
  file_server_find_lib(FILE_SERVER_BOOST_JSON boost_json)
  file_server_find_lib(FILE_SERVER_BOOST_CONTAINER boost_container)
  file_server_find_lib(FILE_SERVER_BOOST_SYSTEM boost_system)
endif()

if(FILE_SERVER_SYS_LIB_DIR)
  file_server_find_lib(FILE_SERVER_SQLITE sqlite3 "${FILE_SERVER_SYS_LIB_DIR}")
  file_server_find_lib(FILE_SERVER_CRYPTO crypto "${FILE_SERVER_SYS_LIB_DIR}")
else()
  file_server_find_lib(FILE_SERVER_SQLITE sqlite3)
  file_server_find_lib(FILE_SERVER_CRYPTO crypto)
endif()
set(CMAKE_FIND_LIBRARY_SUFFIXES ${_file_server_saved_suffixes})

set(FILE_SERVER_LIB_SOURCES
  src/log.cpp
  src/config/app_config.cpp
  src/multipart/multipart_parser.cpp
  src/encryption/aes_gcm.cpp
  src/storage/file_storage.cpp
  src/storage/metadata_repository.cpp
  src/service/file_service.cpp
  src/http/responses.cpp
  src/http/router.cpp
  src/http/http_server.cpp
  src/api/files_controller.cpp
)

add_library(file_upload_core STATIC ${FILE_SERVER_LIB_SOURCES})
target_include_directories(file_upload_core PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_include_directories(file_upload_core SYSTEM PUBLIC
  "${FILE_SERVER_BOOST_INCLUDE}"
  "${FILE_SERVER_SYS_INCLUDE}"
)
if(FILE_SERVER_SYS_ARCH_INCLUDE)
  target_include_directories(file_upload_core SYSTEM PUBLIC "${FILE_SERVER_SYS_ARCH_INCLUDE}")
endif()
target_compile_features(file_upload_core PUBLIC cxx_std_20)
target_compile_options(file_upload_core PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(file_upload_core PUBLIC
  "${FILE_SERVER_BOOST_JSON}"
  "${FILE_SERVER_BOOST_CONTAINER}"
  "${FILE_SERVER_BOOST_SYSTEM}"
  "${FILE_SERVER_SQLITE}"
  "${FILE_SERVER_CRYPTO}"
  Threads::Threads
  ${CMAKE_DL_LIBS}
)

add_executable(file_upload_server src/main.cpp)
target_link_libraries(file_upload_server PRIVATE file_upload_core)
set_target_properties(file_upload_server PROPERTIES
  OUTPUT_NAME file_upload_server
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

enable_testing()
add_executable(file_upload_server_tests
  tests/test_main.cpp
  tests/test_multipart.cpp
  tests/test_aes_gcm.cpp
  tests/test_upload_api.cpp
  tests/test_list_api.cpp
  tests/test_delete_api.cpp
  tests/test_download_api.cpp
  tests/test_common_http.cpp
)
target_include_directories(file_upload_server_tests PRIVATE "${CMAKE_SOURCE_DIR}/tests")
target_link_libraries(file_upload_server_tests PRIVATE file_upload_core)
target_compile_options(file_upload_server_tests PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(file_upload_server_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME file_upload_server_tests COMMAND file_upload_server_tests)

message(STATUS "Boost headers: ${FILE_SERVER_BOOST_INCLUDE}")
message(STATUS "Boost.JSON: ${FILE_SERVER_BOOST_JSON}")
message(STATUS "SQLite: ${FILE_SERVER_SQLITE}")
message(STATUS "OpenSSL crypto: ${FILE_SERVER_CRYPTO}")
