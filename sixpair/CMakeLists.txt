cmake_minimum_required(VERSION 3.20)

if(WIN32 AND NOT DEFINED CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VCPKG_ROOT})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE FILEPATH "vcpkg toolchain")
    set(VCPKG_TARGET_TRIPLET "x64-windows" CACHE STRING "vcpkg triplet")
endif()

project(sixpair VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find libusb headers and library.
# vcpkg's toolchain file sets CMAKE_PREFIX_PATH so find_path/find_library
# look in the right place automatically — no pkg-config needed.
find_path(LIBUSB_INCLUDE_DIR NAMES libusb.h PATH_SUFFIXES libusb-1.0)
find_library(LIBUSB_LIBRARY NAMES usb-1.0 libusb-1.0)

if(NOT LIBUSB_INCLUDE_DIR OR NOT LIBUSB_LIBRARY)
    message(FATAL_ERROR
        "Could not find libusb-1.0.\n"
        "If using vcpkg, make sure you ran: vcpkg install libusb\n"
        "and pass -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake")
endif()

message(STATUS "libusb include: ${LIBUSB_INCLUDE_DIR}")
message(STATUS "libusb library: ${LIBUSB_LIBRARY}")

add_executable(sixpair src/main.cpp)
target_include_directories(sixpair PRIVATE ${LIBUSB_INCLUDE_DIR})
target_link_libraries(sixpair PRIVATE ${LIBUSB_LIBRARY})

install(TARGETS sixpair RUNTIME DESTINATION bin)