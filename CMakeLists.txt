cmake_minimum_required(VERSION 3.11)

set(PROJECT_VERSION "0.1.0")

# Project name and version
project(PySysLinkBase VERSION ${PROJECT_VERSION})


set(INSTALLED_STATIC_LIB_NAME "PySysLinkBase-${PROJECT_VERSION}")


# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

option(BUILD_EXAMPLES "Build the examples" OFF)

# Without logging, neither spdlog nor fmt are needed. The plugins built with this package follow this option, and they can be
# mixed with others that do not.
option(PYSYSLINK_LOGGING "Include the log messages" ON)
if(NOT PYSYSLINK_LOGGING)
    add_compile_definitions(PYSYSLINK_LOGGING_DISABLED)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Check if the user has already set CMAKE_INSTALL_PREFIX
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    # Configure default installation paths based on the platform
    if(WIN32)
        set(CMAKE_INSTALL_PREFIX "C:/Program Files" CACHE PATH "Install path" FORCE)
    elseif(APPLE)
        set(CMAKE_INSTALL_PREFIX "/Applications" CACHE PATH "Install path" FORCE)
    else() # Assume Linux or other Unix-like systems
        set(CMAKE_INSTALL_PREFIX "/usr/local" CACHE PATH "Install path" FORCE)
    endif()
endif()

# Print the chosen installation path
message(STATUS "Default install path: ${CMAKE_INSTALL_PREFIX}")



include(cmake/PySysLinkTools.cmake)

# A folder where the headers of this source tree have the path that they have when installed, <PySysLinkBase/...>. It is for the
# tests and the examples, that would take the ones that may be installed without this.
function(create_installed_headers INCLUDE_DIR)
    file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS RELATIVE ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/src/*.h)
    foreach(HEADER ${HEADERS})
        file(GENERATE OUTPUT ${INCLUDE_DIR}/PySysLinkBase/${HEADER} CONTENT "#include \"${PROJECT_SOURCE_DIR}/src/${HEADER}\"\n")
    endforeach()
endfunction()

# Add subdirectories
add_subdirectory(src)


include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

if(BUILD_EXAMPLES)
    add_subdirectory(Examples)
endif()

set(PY_SYS_LINK_BASE_INCLUDE_DIRS "${CMAKE_INSTALL_PREFIX}/include")
set(PY_SYS_LINK_BASE_LIBRARIES "${CMAKE_INSTALL_PREFIX}/lib${INSTALLED_STATIC_LIB_NAME}.a")

message("CMAKE_INSTALL_PREFIX: ${CMAKE_INSTALL_PREFIX}")

# Define installation rules for the project
install(DIRECTORY src/                # Install headers
    DESTINATION include/PySysLinkBase
    FILES_MATCHING PATTERN "*.h"
)

install(TARGETS PySysLinkBase
    EXPORT PySysLinkBaseTargets # Associate this target with the export
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)


install(TARGETS PySysLinkBase_exe
    RUNTIME DESTINATION bin
)

# The libraries of the compiler, that are not in Windows. All the plugins use these ones.
if(MINGW)
    get_filename_component(COMPILER_DIR ${CMAKE_CXX_COMPILER} DIRECTORY)
    install(FILES
        ${COMPILER_DIR}/libstdc++-6.dll
        ${COMPILER_DIR}/libgcc_s_seh-1.dll
        ${COMPILER_DIR}/libwinpthread-1.dll
        DESTINATION bin
    )
endif()

include(CMakePackageConfigHelpers)

# Generate the package configuration file for PySysLinkBase
install(EXPORT PySysLinkBaseTargets
    FILE PySysLinkBaseTargets.cmake
    NAMESPACE PySysLinkBase::
    DESTINATION lib/cmake/PySysLinkBase
)

# Set the include directories and libraries for the package
set(PACKAGE_INCLUDE_DIRS "${CMAKE_INSTALL_PREFIX}/include")
set(PACKAGE_LIBRARIES "${CMAKE_INSTALL_PREFIX}/lib")

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/PySysLinkBaseConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY AnyNewerVersion
)

# Create and install the config file
configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/PySysLinkBaseConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/PySysLinkBaseConfig.cmake
    INSTALL_DESTINATION lib/cmake/PySysLinkBase
)
install(FILES 
    ${CMAKE_CURRENT_BINARY_DIR}/PySysLinkBaseConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/PySysLinkBaseConfigVersion.cmake
    cmake/PySysLinkTools.cmake
    DESTINATION lib/cmake/PySysLinkBase
)


# Ensure the libraries are installed correctly
install(TARGETS PySysLinkBase
        ARCHIVE DESTINATION lib
        LIBRARY DESTINATION lib)


if(UNIX AND NOT APPLE) # Linux-specific
    install(CODE "execute_process(COMMAND ldconfig)")
endif()


# --- CPack configuration begin ---
include(InstallRequiredSystemLibraries)

# Basic package settings.
set(CPACK_PACKAGE_NAME "PySysLinkBase")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_CONTACT "pellousabiaga@gmail.com")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "PySysLinkBase: A C++ Library for dynamic system simulation")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")  # Optional if you have a LICENSE file.

# Set the prefix directory for the files installed by your installer.
set(CPACK_PACKAGING_INSTALL_PREFIX "${CMAKE_INSTALL_PREFIX}")

# Specify the supported generators for Linux.
# This example will create DEB, TGZ, and RPM packages.
set(CPACK_GENERATOR "DEB;TGZ;RPM")

set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${CPACK_PACKAGE_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")

# DEB-specific settings.
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Pello Usabiaga")  # Required field.
# Optionally, add dependency list in a comma-separated string (example below):
# set(CPACK_DEBIAN_PACKAGE_DEPENDS "libboost-all-dev, other-dependency")

# RPM-specific settings (if applicable).
set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-only")
set(CPACK_RPM_PACKAGE_RELEASE 1)

# TGZ options if necessary; these are usually minimal.
# (CPack will generate a compressed archive in TGZ format.)

# Tell CPack to generate the packages.
include(CPack)
# --- CPack configuration end ---
