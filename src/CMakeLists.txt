# -------------------------------------------------------------------
# Core library
# -------------------------------------------------------------------
add_library(PySysLinkBaseCore OBJECT
    SimulationModel.cpp
    ModelParser.cpp
    ISimulationBlock.cpp
    SampleTime.cpp
    BlockTypeSupportPluginLoader.cpp
    DynamicLibrary.cpp
    SimulationManager.cpp
    PortLink.cpp
    SpdlogManager.cpp
    BlockEventsHandler.cpp
    FullySupportedSignalValue.cpp
    SimulationOutput.cpp
    ContinuousAndOde/BasicOdeSolver.cpp
    ContinuousAndOde/EulerForwardStepSolver.cpp
    ContinuousAndOde/EulerBackwardStepSolver.cpp
    ContinuousAndOde/SolverFactory.cpp
    PortsAndSignalValues/InputPort.cpp 
    PortsAndSignalValues/OutputPort.cpp 
    PortsAndSignalValues/Port.cpp 
    PortsAndSignalValues/PortTypeMetadata.cpp
)

set_target_properties(PySysLinkBaseCore PROPERTIES 
    POSITION_INDEPENDENT_CODE ON
)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_executable(PySysLinkBase_exe main.cpp)
if(WIN32)
    target_sources(PySysLinkBase_exe PRIVATE PySysLinkBase.rc)
endif()
set_property(TARGET PySysLinkBase_exe PROPERTY OUTPUT_NAME PySysLinkBase)

# What --version shows. The bundle gives its own version, as it is the one that the users install.
set(PYSYSLINK_RELEASE_VERSION "${PROJECT_VERSION}" CACHE STRING "Version of the release")
target_compile_definitions(PySysLinkBase_exe PRIVATE PYSYSLINK_RELEASE_VERSION="${PYSYSLINK_RELEASE_VERSION}")

# -------------------------------------------------------------------
# YAML-CPP (system)
# -------------------------------------------------------------------
pysyslink_link_yaml_cpp(PySysLinkBaseCore)
pysyslink_link_yaml_cpp(PySysLinkBase_exe)

# -------------------------------------------------------------------
# dl
# -------------------------------------------------------------------
target_link_libraries(PySysLinkBaseCore PRIVATE ${CMAKE_DL_LIBS})
target_link_libraries(PySysLinkBase_exe PRIVATE ${CMAKE_DL_LIBS})

# -------------------------------------------------------------------
# spdlog (system)
# -------------------------------------------------------------------


if(PYSYSLINK_LOGGING)
    find_package(fmt REQUIRED)
    find_package(spdlog REQUIRED)

    target_link_libraries(PySysLinkBaseCore
        PRIVATE
            spdlog::spdlog_header_only
            fmt::fmt
    )
    target_link_libraries(PySysLinkBase_exe PRIVATE fmt::fmt)
endif()

# -------------------------------------------------------------------
# Eigen3 (system)
# -------------------------------------------------------------------
find_package(Eigen3 REQUIRED NO_MODULE)
target_link_libraries(PySysLinkBaseCore PUBLIC Eigen3::Eigen)
target_link_libraries(PySysLinkBase_exe PUBLIC Eigen3::Eigen)

# -------------------------------------------------------------------
# HDF5 (system)
# -------------------------------------------------------------------
if(WIN32)
    # The HDF5 of MSYS2 uses zlib-ng, and libsz.a does not include libaec.a
    pysyslink_add_static_library(zlib-static z-ng)
    pysyslink_add_static_library(aec-static aec)
    pysyslink_add_static_library(sz-static sz aec-static ws2_32 shlwapi)
else()
    find_package(ZLIB REQUIRED)
    pysyslink_add_static_library(zlib-static z)
    pysyslink_add_static_library(sz-static sz)
endif()

set(HDF5_USE_STATIC_LIBRARIES TRUE)
find_package(HDF5 REQUIRED COMPONENTS C CXX)
pysyslink_add_static_library(hdf5-static hdf5)
pysyslink_add_static_library(hdf5-cpp-static hdf5_cpp)

target_include_directories(PySysLinkBaseCore PRIVATE ${HDF5_INCLUDE_DIRS})
target_link_libraries(PySysLinkBaseCore PRIVATE
    hdf5-cpp-static
    hdf5-static
    zlib-static
    sz-static
)

target_link_libraries(PySysLinkBase_exe PRIVATE
    hdf5-cpp-static
    hdf5-static
    zlib-static
    sz-static
)

message(STATUS "HDF5_INCLUDE_DIRS: ${HDF5_INCLUDE_DIRS}")
message(STATUS "HDF5_LIBRARIES: ${HDF5_LIBRARIES}")

# -------------------------------------------------------------------
# HighFive
# -------------------------------------------------------------------
find_package(HighFive REQUIRED)


# -------------------------------------------------------------------
# Filesystem
# -------------------------------------------------------------------

# only if GCC version is 8 or lower, we need to link with stdc++fs for filesystem support

IF (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    EXECUTE_PROCESS(
        COMMAND ${CMAKE_CXX_COMPILER} -dumpversion
        OUTPUT_VARIABLE GCC_VERSION
    )
    if (GCC_VERSION VERSION_LESS 9)
        target_link_libraries(PySysLinkBaseCore PRIVATE stdc++fs)
        target_link_libraries(PySysLinkBase_exe PRIVATE stdc++fs)
    endif()
endif()

# -------------------------------------------------------------------
# argparse (FetchContent, header-only)
# -------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(
    argparse
    GIT_REPOSITORY https://github.com/p-ranav/argparse.git
)
FetchContent_MakeAvailable(argparse)

target_link_libraries(PySysLinkBase_exe PRIVATE argparse)


# -------------------------------------------------------------------
# Final static library
# -------------------------------------------------------------------
add_library(PySysLinkBase STATIC
  $<TARGET_OBJECTS:PySysLinkBaseCore>
)

target_link_libraries(PySysLinkBase
    PUBLIC
        Eigen3::Eigen
)

target_link_libraries(PySysLinkBase PRIVATE ${CMAKE_DL_LIBS})

if(NOT PYSYSLINK_LOGGING)
    target_compile_definitions(PySysLinkBase INTERFACE PYSYSLINK_LOGGING_DISABLED)
endif()

set_target_properties(PySysLinkBase PROPERTIES 
    POSITION_INDEPENDENT_CODE ON
    VERSION ${PROJECT_VERSION}
    OUTPUT_NAME "${INSTALLED_STATIC_LIB_NAME}"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

target_include_directories(PySysLinkBase
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<INSTALL_INTERFACE:include>
)

# Link core library also into executable
target_sources(PySysLinkBase_exe PRIVATE $<TARGET_OBJECTS:PySysLinkBaseCore>)
target_link_libraries(PySysLinkBase_exe PRIVATE PySysLinkBaseCore)

pysyslink_set_link_options(PySysLinkBase_exe)
if(NOT WIN32)
    # The plugins take from the program the symbols that they do not have
    target_link_options(PySysLinkBase_exe PRIVATE -Wl,--export-dynamic)
endif()
