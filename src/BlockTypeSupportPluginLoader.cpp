#include "BlockTypeSupportPluginLoader.h"
#include <filesystem>
#include "Logging.h"
#include "SpdlogManager.h"
#include "DynamicLibrary.h"

namespace PySysLinkBase
{
    std::map<std::string, std::shared_ptr<IBlockFactory>> BlockTypeSupportPluginLoader::LoadPlugins(const std::string& pluginDirectory, std::map<std::string, PySysLinkBase::ConfigurationValue> pluginConfiguration) {
        std::map<std::string, std::shared_ptr<IBlockFactory>> factoryRegistry;
        
        for (const auto& pluginPath : this->FindSharedLibraries(pluginDirectory)) {
            PSL_LOG_DEBUG("engine/plugins", "Trying to open plugin: {}", pluginPath);

            void* handle = DynamicLibrary::Open(pluginPath, DynamicLibrary::GLOBAL);
            if (!handle) {
                PSL_LOG_WARN("engine/plugins", "The plugin {} could not be loaded, its blocks are not available: {}", pluginPath, DynamicLibrary::GetError());
                continue;
            }

            // The plugins built without logging do not have it
            if (auto registerLogger = reinterpret_cast<void(*)(const PslLogger*)>(DynamicLibrary::FindSymbol(handle, "RegisterLogger")))
            {
                if (SpdlogManager::GetLogger())
                {
                    registerLogger(SpdlogManager::GetLogger());
                }
            }
            else if (DynamicLibrary::FindSymbol(handle, "RegisterSpdlogLogger"))
            {
                // It would use a logger that it does not have
                PSL_LOG_WARN("engine/plugins", "The plugin {} was built for an older version of PySysLinkBase, its blocks are not available. Build it again with this version.", pluginPath);
                continue;
            }

            auto registerFuncFactory = reinterpret_cast<void(*)(std::map<std::string, std::shared_ptr<IBlockFactory>>&, std::map<std::string, PySysLinkBase::ConfigurationValue>)>(DynamicLibrary::FindSymbol(handle, "RegisterBlockFactories"));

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
                    if (DynamicLibrary::HasLibraryName(filename, "BlockTypeSupports")) {
                        sharedLibraries.push_back(it->path().string());
                    }
                }
            }
        } catch (const std::filesystem::filesystem_error& e) {
            PSL_LOG_WARN("engine/plugins", "Error accessing directory: {}", e.what());
        }

        return sharedLibraries;
    }
} // namespace PySysLinkBase
