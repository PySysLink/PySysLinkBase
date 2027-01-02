# Functions to build the engine and the plugins in Linux and in Windows. They are installed with the package of PySysLinkBase,
# so the plugins have them after find_package(PySysLinkBase).

# pysyslink_add_static_library(<target> <library> [<libraries that it needs>...])
# An imported target with the static library of the system (lib<library>.a), never with the shared one, as the packages have to
# work without it.
function(pysyslink_add_static_library TARGET LIBRARY)
    if(TARGET ${TARGET})
        return()
    endif()
    string(MAKE_C_IDENTIFIER "PYSYSLINK_STATIC_${LIBRARY}" LIBRARY_PATH)
    find_library(${LIBRARY_PATH} NAMES lib${LIBRARY}.a)
    if(NOT ${LIBRARY_PATH})
        message(FATAL_ERROR "The static library lib${LIBRARY}.a was not found")
    endif()
    message(STATUS "Static library: ${${LIBRARY_PATH}}")
    add_library(${TARGET} STATIC IMPORTED)
    set_target_properties(${TARGET} PROPERTIES IMPORTED_LOCATION "${${LIBRARY_PATH}}" INTERFACE_LINK_LIBRARIES "${ARGN}")
endfunction()

# Links yaml-cpp, the static one
function(pysyslink_link_yaml_cpp TARGET)
    find_package(yaml-cpp REQUIRED)
    pysyslink_add_static_library(yaml-cpp-static yaml-cpp)
    # Without this, its headers are the ones of the DLL
    set_target_properties(yaml-cpp-static PROPERTIES INTERFACE_COMPILE_DEFINITIONS "$<$<PLATFORM_ID:Windows>:YAML_CPP_STATIC_DEFINE>")
    target_link_libraries(${TARGET} PRIVATE yaml-cpp-static)
endfunction()

# The link options of the engine and of the plugins.
# The library of C++: in Linux each file has its own copy. In Windows they have to share the one that is installed in bin, as with
# a copy in each DLL std::uncaught_exceptions is wrong after an exception goes from one to another.
function(pysyslink_set_link_options TARGET)
    if(WIN32)
        # A DLL only exports its own functions, and not the ones of the static libraries that it has
        target_link_options(${TARGET} PRIVATE -Wl,--exclude-libs,ALL)
    else()
        target_link_options(${TARGET} PRIVATE -static-libstdc++ -static-libgcc)
    endif()
endfunction()
