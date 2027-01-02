#include "DynamicLibrary.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <algorithm>
#include <filesystem>
#include <vector>
#else
#include <dlfcn.h>
#endif

namespace PySysLinkBase::DynamicLibrary
{
#ifdef _WIN32
    namespace
    {
        thread_local DWORD lastError = ERROR_SUCCESS;

        std::string ToUtf8(const std::wstring& text)
        {
            const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
            std::string result(size, '\0');
            WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
            return result;
        }
    }

    void* Open(const std::string& path, int options)
    {
        std::filesystem::path libraryPath = std::filesystem::u8path(path);
        DWORD flags = 0;
        if (libraryPath.has_parent_path())
        {
            // Also searches the libraries that it needs in its folder, but only if the path is absolute and has no "/"
            libraryPath = std::filesystem::absolute(libraryPath).make_preferred();
            flags = LOAD_WITH_ALTERED_SEARCH_PATH;
        }

        if (options & ONLY_LOADED)
        {
            HMODULE loaded = nullptr;
            lastError = GetModuleHandleExW(0, libraryPath.c_str(), &loaded) ? ERROR_SUCCESS : GetLastError();
            return reinterpret_cast<void*>(loaded);
        }

        // Without this, some errors are also shown in a window, and the program waits until it is closed
        DWORD previousMode = 0;
        SetThreadErrorMode(SEM_FAILCRITICALERRORS, &previousMode);
        const HMODULE library = LoadLibraryExW(libraryPath.c_str(), nullptr, flags);
        lastError = library ? ERROR_SUCCESS : GetLastError();
        SetThreadErrorMode(previousMode, nullptr);
        return reinterpret_cast<void*>(library);
    }

    void* FindSymbol(void* library, const std::string& name)
    {
        const FARPROC symbol = GetProcAddress(static_cast<HMODULE>(library), name.c_str());
        lastError = symbol ? ERROR_SUCCESS : GetLastError();
        return reinterpret_cast<void*>(symbol);
    }

    void* FindLoadedSymbol(const std::string& name)
    {
        std::vector<HMODULE> libraries(256);
        DWORD size = 0;
        while (EnumProcessModules(GetCurrentProcess(), libraries.data(), static_cast<DWORD>(libraries.size() * sizeof(HMODULE)), &size) &&
            size > libraries.size() * sizeof(HMODULE))
        {
            libraries.resize(size / sizeof(HMODULE));
        }
        libraries.resize(std::min<std::size_t>(libraries.size(), size / sizeof(HMODULE)));
        for (const HMODULE library : libraries)
        {
            if (void* symbol = FindSymbol(library, name))
            {
                return symbol;
            }
        }
        return nullptr;
    }

    void Close(void* library)
    {
        lastError = FreeLibrary(static_cast<HMODULE>(library)) ? ERROR_SUCCESS : GetLastError();
    }

    std::string GetError()
    {
        wchar_t* text = nullptr;
        const DWORD size = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr, lastError, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
        std::wstring message(text ? text : L"", size);
        LocalFree(text);
        message.erase(message.find_last_not_of(L" \r\n") + 1);

        std::string error = ToUtf8(message) + " (error " + std::to_string(lastError) + ")";
        if (lastError == ERROR_MOD_NOT_FOUND)
        {
            // Windows gives the same error in both cases, and does not say the name
            error += " The file does not exist, or one of the DLLs that it needs is missing.";
        }
        return error;
    }

    std::string GetPathOf(const void* address)
    {
        HMODULE library = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                static_cast<const wchar_t*>(address), &library))
        {
            return "";
        }
        std::vector<wchar_t> path(MAX_PATH);
        DWORD size = GetModuleFileNameW(library, path.data(), static_cast<DWORD>(path.size()));
        while (size == path.size())
        {
            path.resize(path.size() * 2);
            size = GetModuleFileNameW(library, path.data(), static_cast<DWORD>(path.size()));
        }
        return ToUtf8(std::wstring(path.data(), size));
    }
#else
    void* Open(const std::string& path, int options)
    {
        return dlopen(path.c_str(), (options & LAZY ? RTLD_LAZY : RTLD_NOW) | (options & GLOBAL ? RTLD_GLOBAL : RTLD_LOCAL) |
            (options & ONLY_LOADED ? RTLD_NOLOAD : 0));
    }

    void* FindSymbol(void* library, const std::string& name)
    {
        return dlsym(library, name.c_str());
    }

    void* FindLoadedSymbol(const std::string& name)
    {
        return dlsym(RTLD_DEFAULT, name.c_str());
    }

    void Close(void* library)
    {
        dlclose(library);
    }

    std::string GetError()
    {
        const char* error = dlerror();
        return error ? error : "unknown error";
    }

    std::string GetPathOf(const void* address)
    {
        Dl_info info;
        return dladdr(address, &info) && info.dli_fname ? info.dli_fname : "";
    }
#endif

    bool HasLibraryName(const std::string& fileName, const std::string& start)
    {
        const std::string extension = EXTENSION;
        return fileName.rfind("lib" + start, 0) == 0 && fileName.size() >= extension.size() &&
            fileName.compare(fileName.size() - extension.size(), extension.size(), extension) == 0;
    }
} // namespace PySysLinkBase::DynamicLibrary
