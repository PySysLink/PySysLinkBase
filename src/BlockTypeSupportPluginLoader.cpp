#include "BlockTypeSupportPluginLoader.h"
#include <filesystem>
#include "Logging.h"
#include "SpdlogManager.h"
#include <dlfcn.h>

namespace PySysLinkBase
{
    std::map<std::string, std::shared_ptr<IBlockFactory>> BlockTypeSupportPluginLoader::LoadPlugins(const std::string& pluginDirectory, std::map<std::string, PySysLinkBase::ConfigurationValue> pluginConfiguration) {
        std::map<std::string, std::shared_ptr<IBlockFactory>> factoryRegistry;
        
        for (const auto& pluginPath : this->FindSharedLibraries(pluginDirectory)) {
            PSL_LOG_DEBUG("engine/plugins", "Trying to open plugin: {}", pluginPath);

            void* handle = dlopen(pluginPath.c_str(), RTLD_GLOBAL | RTLD_NOW);
            if (!handle) {
                PSL_LOG_WARN("engine/plugins", "The plugin {} could not be loaded, its blocks are not available: {}", pluginPath, dlerror());
                continue;
            }

            // The plugins built without logging do not have it
            if (auto registerLogger = reinterpret_cast<void(*)(const PslLogger*)>(dlsym(handle, "RegisterLogger")))
            {
                if (SpdlogManager::GetLogger())
                {
                    registerLogger(SpdlogManager::GetLogger());
                }
            }
            else if (dlsym(handle, "RegisterSpdlogLogger"))
            {
                // It would use a logger that it does not have
                PSL_LOG_WARN("engine/plugins", "The plugin {} was built for an older version of PySysLinkBase, its blocks are not available. Build it again with this version.", pluginPath);
                continue;
            }

            auto registerFuncFactory = reinterpret_cast<void(*)(std::map<std::string, std::shared_ptr<IBlockFactory>>&, std::map<std::string, PySysLinkBase::ConfigurationValue>)>(dlsym(handle, "RegisterBlockFactories"));

            if (!registerFuncFactory) {
                PSL_LOG_WARN("engine/plugins", "The plugin {} does not have the function RegisterBlockFactories, its blocks are not available", pluginPath);
                continue;
            }

            registerFuncFactory(factoryRegistry, pluginConfiguration);

            PSL_LOG_DEBUG("engine/plugins", "Plugin loaded: {}", pluginPath);
        }
        return factoryRegistry;
    }

    std::vector<std::string> BlockTypeSupportPluginLoader::FindSharedLibraries(const std::string& searchDirectory) {
        std::vector<std::string> sharedLibraries;

        try {
            // Use recursive_directory_iterator to look in subfolders (depth 1)
            for (auto it = std::filesystem::recursive_directory_iterator(searchDirectory); it != std::filesystem::recursive_directory_iterator(); ++it) {
                if (it.depth() > 1) continue; // Only top-level and first-level subfolders
                if (it->is_regular_file()) {
                    const std::string filename = it->path().filename().string();
                    if (filename.find("libBlockTypeSupports") == 0 && this->StringEndsWith(filename, ".so")) {
                        sharedLibraries.push_back(it->path().string());
                    }
                }
            }
        } catch (const std::filesystem::filesystem_error& e) {
            PSL_LOG_WARN("engine/plugins", "Error accessing directory: {}", e.what());
        }

        return sharedLibraries;
    }

    bool BlockTypeSupportPluginLoader::StringEndsWith(const std::string& str, const std::string& suffix) {
        return str.size() >= suffix.size() &&
            str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0;
    }
} // namespace PySysLinkBase
