#ifndef SRC_DYNAMIC_LIBRARY
#define SRC_DYNAMIC_LIBRARY

#include <string>

// The shared libraries that are loaded at run time, in Linux (dlopen) and in Windows (LoadLibrary). The engine and the plugins
// use this instead of the functions of the system. All the paths and texts are UTF-8.
namespace PySysLinkBase::DynamicLibrary
{
#ifdef _WIN32
    inline constexpr const char* EXTENSION = ".dll";
#else
    inline constexpr const char* EXTENSION = ".so";
#endif

    // Options of Open. LAZY and GLOBAL are only for Linux: in Windows the symbols are always resolved when loading, and they are
    // never global.
    enum OpenOptions
    {
        NONE = 0,
        LAZY = 1,       // The functions are searched the first time that they are called
        GLOBAL = 2,     // The symbols are available for the libraries loaded later
        ONLY_LOADED = 4 // Null if the library was not loaded before
    };

    // Null if it can not be loaded. The libraries that it needs are also searched in its own folder in Windows; in Linux, where
    // its RPATH says.
    void* Open(const std::string& path, int options = NONE);

    // Null if there is not a symbol with that name
    void* FindSymbol(void* library, const std::string& name);

    // The same, in the program and the libraries that are already loaded (in Linux, the global ones)
    void* FindLoadedSymbol(const std::string& name);

    void Close(void* library);

    // The reason of the last error of the functions above, in this thread. It has to be asked just after the error.
    std::string GetError();

    // The path of the library (or program) that has this function or variable, empty if it is not found
    std::string GetPathOf(const void* address);

    // If a file is a shared library whose name starts with "lib" and this text. The import libraries (.dll.a) are not.
    bool HasLibraryName(const std::string& fileName, const std::string& start);
} // namespace PySysLinkBase::DynamicLibrary

#endif /* SRC_DYNAMIC_LIBRARY */
