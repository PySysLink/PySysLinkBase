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

# The headers of this source tree with the path that they have when installed, instead of the ones that may be installed
set(TEST_INCLUDE_DIR ${CMAKE_CURRENT_BINARY_DIR}/include)
file(MAKE_DIRECTORY ${TEST_INCLUDE_DIR})
file(CREATE_LINK ${PROJECT_SOURCE_DIR}/src ${TEST_INCLUDE_DIR}/PySysLinkBase SYMBOLIC)

add_executable(PySysLinkBaseTests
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
    PySysLinkBaseCore gtest_main Eigen3::Eigen yaml-cpp)
if(PYSYSLINK_LOGGING)
    find_package(fmt REQUIRED)
    target_link_libraries(PySysLinkBaseTests PRIVATE fmt::fmt)
endif()

include(GoogleTest)
gtest_discover_tests(PySysLinkBaseTests)
