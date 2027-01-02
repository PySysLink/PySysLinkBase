include(FetchContent)
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/release-1.12.1.zip
)
# For Windows: prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

find_package(Eigen3 REQUIRED NO_MODULE)

set(TEST_INCLUDE_DIR ${CMAKE_CURRENT_BINARY_DIR}/include)
create_installed_headers(${TEST_INCLUDE_DIR})

add_executable(PySysLinkBaseTests
    DynamicLibrary_test.cpp
    Logging_test.cpp
    ModelParser_test.cpp
    PortsAndSampleTimes_test.cpp
    SimulationModel_test.cpp
    SimulationManager_test.cpp
    SimulationOutput_test.cpp
    Solvers_test.cpp
)
target_include_directories(PySysLinkBaseTests BEFORE PRIVATE ${TEST_INCLUDE_DIR})
target_include_directories(PySysLinkBaseTests PRIVATE ${HDF5_INCLUDE_DIRS})
target_compile_definitions(PySysLinkBaseTests PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(PySysLinkBaseTests PRIVATE
    PySysLinkBaseCore gtest_main Eigen3::Eigen)
pysyslink_link_yaml_cpp(PySysLinkBaseTests)
if(PYSYSLINK_LOGGING)
    find_package(fmt REQUIRED)
    target_link_libraries(PySysLinkBaseTests PRIVATE fmt::fmt)
endif()

# A library to load, in a folder with a space and letters that are not ASCII
add_library(DynamicLibraryTest SHARED DynamicLibraryTest.cpp)
set(TEST_LIBRARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/Iñaki models")
set_target_properties(DynamicLibraryTest PROPERTIES
    PREFIX lib LIBRARY_OUTPUT_DIRECTORY "${TEST_LIBRARY_DIR}" RUNTIME_OUTPUT_DIRECTORY "${TEST_LIBRARY_DIR}")
target_compile_definitions(PySysLinkBaseTests PRIVATE TEST_LIBRARY_DIR="${TEST_LIBRARY_DIR}")
add_dependencies(PySysLinkBaseTests DynamicLibraryTest)

include(GoogleTest)
gtest_discover_tests(PySysLinkBaseTests)
