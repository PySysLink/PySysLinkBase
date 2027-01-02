// src/main.cpp

#include <argparse/argparse.hpp>
#include <yaml-cpp/yaml.h>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <memory>
#include <vector>

#include "SimulationModel.h"
#include "ModelParser.h"
#include "IBlockFactory.h"
#include "BlockTypeSupportPluginLoader.h"
#include "SimulationManager.h"
#include "SpdlogManager.h"
#include "Logging.h"
#include "BlockEventsHandler.h"
#include "SimulationOptions.h"
#include "SimulationOutput.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

// The messages are in UTF-8 and have ANSI colors, and the console has to know it. The previous encoding is restored at exit, as
// it is also used by the next programs.
struct ConsoleConfiguration {
    const UINT previousEncoding = GetConsoleOutputCP();
    ConsoleConfiguration() {
        SetConsoleOutputCP(CP_UTF8);
        const HANDLE console = GetStdHandle(STD_ERROR_HANDLE);
        DWORD mode = 0;
        if (GetConsoleMode(console, &mode)) { // It fails if the messages do not go to a console
            SetConsoleMode(console, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
    ~ConsoleConfiguration() { SetConsoleOutputCP(previousEncoding); }
};
static const ConsoleConfiguration consoleConfiguration;
#endif

struct SimulationOptionsYaml {
    double startTime;
    double stopTime;
    bool runInNaturalTime;
    double naturalTimeSpeedMultiplier;

    std::vector<std::string> pluginDirs;
    std::vector<std::tuple<std::string,std::string,int>> logs;

    // Optional / advanced
    std::map<std::string,
        std::map<std::string, PySysLinkBase::ConfigurationValue>> solversConfiguration;
    
    std::map<std::string, PySysLinkBase::ConfigurationValue> pluginConfiguration;

    std::string hdf5FileName = "";
    bool saveToFileContinuously = false;
    bool saveToVectors = true;

    bool saveToJson = false;
    std::string outputJsonFile;

    bool automaticRateTransitions = true;
    bool failOnMixedRateTransition = true;
};

struct YamlError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

inline std::string loc(const YAML::Node& n) {
    if (!n.Mark().is_null()) {
        return " (line " + std::to_string(n.Mark().line + 1) +
               ", column " + std::to_string(n.Mark().column + 1) + ")";
    }
    return "";
}

template<typename T>
T get_required(
    const YAML::Node& parent,
    const std::string& key,
    const std::string& path
) {
    if (!parent[key]) {
        throw YamlError(
            "Missing required key: " + path + "." + key + loc(parent)
        );
    }

    try {
        return parent[key].as<T>();
    } catch (const YAML::Exception& e) {
        throw YamlError(
            "Invalid value for key: " + path + "." + key +
            loc(parent[key]) + "\n  Reason: " + e.what()
        );
    }
}

// Optional keys helper
template<typename T>
T get_optional(
    const YAML::Node& parent,
    const std::string& key,
    const T& defaultValue
) {
    if (!parent[key]) return defaultValue;
    try {
        return parent[key].as<T>();
    } catch (const YAML::Exception& e) {
        throw YamlError("Invalid value for optional key: " + key);
    }
}

namespace YAML {

template<>
struct convert<SimulationOptionsYaml> {
    static bool decode(const Node& node, SimulationOptionsYaml& rhs) {
        if (!node.IsMap()) {
            throw YamlError("Root of options YAML must be a map");
        }

        const std::string path = "options";

        rhs.startTime = get_required<double>(node, "StartTime", path);
        rhs.stopTime  = get_required<double>(node, "StopTime", path);
        rhs.runInNaturalTime =
            get_required<bool>(node, "RunInNaturalTime", path);
        rhs.naturalTimeSpeedMultiplier =
            get_required<double>(node, "NaturalTimeSpeedMultiplier", path);
        rhs.pluginDirs = get_required<std::vector<std::string>>(node, "PluginDirs", path);
        
        rhs.hdf5FileName =
            get_optional<std::string>(node, "HDF5FileName", "");

        rhs.saveToFileContinuously =
            get_optional<bool>(node, "SaveToFileContinuously", false);

        rhs.saveToVectors =
            get_optional<bool>(node, "SaveToVectors", true);

        rhs.saveToJson =
            get_optional<bool>(node, "SaveToJson", false);

        rhs.outputJsonFile =
            get_optional<std::string>(node, "OutputJsonFile", "");

        rhs.automaticRateTransitions =
            get_optional<bool>(node, "AutomaticRateTransitions", true);

        rhs.failOnMixedRateTransition =
            get_optional<bool>(node, "FailOnMixedRateTransition", true);
            
        const auto logsNode =
            get_required<YAML::Node>(node, "BlockIdsInputOrOutputAndIndexesToLog", path);

        if (!logsNode.IsSequence()) {
            throw YamlError(
                path + ".BlockIdsInputOrOutputAndIndexesToLog must be a sequence" +
                loc(logsNode)
            );
        }

        for (std::size_t i = 0; i < logsNode.size(); ++i) {
            const auto& entry = logsNode[i];
            const std::string entryPath =
                path + ".BlockIdsInputOrOutputAndIndexesToLog[" + std::to_string(i) + "]";

            if (!entry.IsSequence() || entry.size() != 3) {
                throw YamlError(
                    entryPath + " must be [string, string, int]" +
                    loc(entry)
                );
            }

            rhs.logs.emplace_back(
                entry[0].as<std::string>(),
                entry[1].as<std::string>(),
                entry[2].as<int>()
            );
        }

        if (node["SolversConfiguration"]) {
            for (const auto& outer : node["SolversConfiguration"]) {
                std::map<std::string, PySysLinkBase::ConfigurationValue> inner;
                for (const auto& inner_pair : outer.second) {
                    const std::string rawKey =
                        inner_pair.first.as<std::string>();

                    auto parsedKey =
                        PySysLinkBase::ModelParser::ParseConfigurationKey(rawKey);

                    inner[parsedKey.keyName] =
                        PySysLinkBase::ModelParser::YamlToConfigurationValue(
                            inner_pair.second,
                            parsedKey.typeName
                        );
                }
                rhs.solversConfiguration[
                    outer.first.as<std::string>()
                ] = inner;
            }
        }

        if (node["PluginConfiguration"]) {
            const auto& pcNode = node["PluginConfiguration"];
            if (!pcNode.IsMap()) {
                throw YamlError(
                    "options.PluginConfiguration must be a map" +
                    loc(pcNode)
                );
            }

            for (const auto& it : pcNode) {
                const std::string rawKey =
                    it.first.as<std::string>();
                try {
                    auto parsedKey =
                        PySysLinkBase::ModelParser::ParseConfigurationKey(rawKey);

                    rhs.pluginConfiguration[parsedKey.keyName] =
                        PySysLinkBase::ModelParser::YamlToConfigurationValue(
                            it.second,
                            parsedKey.typeName
                        );
                } catch (const std::exception& e) {
                    throw YamlError(
                        "Invalid value in options.PluginConfiguration." +
                        rawKey +
                        loc(it.second) +
                        "\n  Reason: " +
                        e.what()
                    );
                }
            }
        }

        return true;
    }
};

}

// The errors that end the program. They are shown also if the program is built without logging.
void reportError([[maybe_unused]] const std::string& message, [[maybe_unused]] bool isSilent) {
#ifdef PYSYSLINK_LOGGING_DISABLED
    if (!isSilent) {
        std::cerr << message << std::endl;
    }
#else
    PSL_LOG_ERROR("engine", "{}", message);
#endif
}

std::vector<std::string> splitTopics(const std::string& text) {
    std::vector<std::string> topics;
    std::istringstream stream(text);
    for (std::string topic; std::getline(stream, topic, ',');) {
        if (!topic.empty()) {
            topics.push_back(topic);
        }
    }
    return topics;
}

void listTopics() {
    std::cout << "Topics of the engine:\n";
    for (const auto& topic : PySysLinkBase::SpdlogManager::GetEngineTopics()) {
        std::cout << "  " << topic << "\n";
    }
    std::cout << "Each plugin has its own topic, like plugin/cpp or plugin/fmu.\n"
              << "A topic can also be given only by its name (solver), and a component selects all its topics (engine).\n";
}

int runMain(int argc, char* argv[], bool& isSilent) {
    argparse::ArgumentParser program("PySysLinkBase", PYSYSLINK_RELEASE_VERSION);

    program.add_argument("model_yaml")
        .help("Path to the simulation model (YAML)");

    program.add_argument("options_yaml")
        .help("Path to the options file (YAML), containing the plugin paths, simulation options and output options");

    program.add_argument("--log-level")
        .help("messages to show in the standard error: silent, error or warning")
        .default_value(std::string("warning"))
        .choices("silent", "error", "warning");

    program.add_argument("--verbose")
        .help("show also the debug messages of these topics, separated by commas")
        .metavar("TOPICS");

    program.add_argument("--extra-verbose")
        .help("show all the messages")
        .default_value(false)
        .implicit_value(true);

    program.add_argument("--list-log-topics")
        .help("show the topics for --verbose, and exit")
        .action([](const std::string&) { listTopics(); std::exit(0); })
        .default_value(false)
        .implicit_value(true)
        .nargs(0);

    std::vector<std::string> topics;
    try {
        program.parse_args(argc, argv);
        if (program.is_used("--verbose")) {
            topics = splitTopics(program.get<std::string>("--verbose"));
        }
        if (program.is_used("--log-level") + program.is_used("--verbose") + program.is_used("--extra-verbose") > 1) {
            throw std::runtime_error("Only one of --log-level, --verbose and --extra-verbose can be used");
        }
    }
    catch (const std::exception &e) {
        std::cerr << e.what() << std::endl;
        std::cerr << program;
        return 1;
    }

    const std::string logLevel = program.get<std::string>("--log-level");
    isSilent = logLevel == "silent";
    PySysLinkBase::SpdlogManager::ConfigureDefaultLogger();
    PySysLinkBase::SpdlogManager::SetTopics(topics);
    PySysLinkBase::SpdlogManager::SetLogLevel(
        program["--extra-verbose"] == true ? PySysLinkBase::LogLevel::extraVerbose :
        program.is_used("--verbose") ? PySysLinkBase::LogLevel::verbose :
        logLevel == "silent" ? PySysLinkBase::LogLevel::off :
        logLevel == "error" ? PySysLinkBase::LogLevel::error : PySysLinkBase::LogLevel::warning);
#ifdef PYSYSLINK_LOGGING_DISABLED
    if (program.is_used("--verbose") || program["--extra-verbose"] == true) {
        std::cerr << "This simulator was built without logging, there are no messages to show" << std::endl;
    }
#endif

    YAML::Node opts;

    try
    {
        opts = YAML::LoadFile(program.get<std::string>("options_yaml"));
    }
    catch (const YAML::BadFile &e)
    {
        reportError("Could not read file: " + program.get<std::string>("options_yaml"), isSilent);
        return 1;
    }

    SimulationOptionsYaml cfg;
    try {
        cfg = opts.as<SimulationOptionsYaml>();
    }
    catch (const YamlError& e) {
        reportError(std::string("Options YAML error:\n") + e.what(), isSilent);
        return 1;
    }
    catch (const YAML::Exception& e) {
        reportError(std::string("YAML parsing error:\n") + e.what(), isSilent);
        return 1;
    }



    // 3) Load all block‐factory plugins
    auto blockEventsHandler = std::make_shared<PySysLinkBase::BlockEventsHandler>();
    std::map<std::string,std::shared_ptr<PySysLinkBase::IBlockFactory>> blockFactories;

    const auto& pluginConfiguration = cfg.pluginConfiguration;

    for (auto &dir: cfg.pluginDirs) {
        PySysLinkBase::BlockTypeSupportPluginLoader loader;
        auto factories = loader.LoadPlugins(dir, pluginConfiguration);
        blockFactories.insert(factories.begin(), factories.end());
    }

    for (const auto& topic : PySysLinkBase::SpdlogManager::GetUnknownTopics()) {
        PSL_LOG_WARN("engine", "There is no log topic \"{}\" in the engine, nor in the loaded plugins. Use --list-log-topics to see them.", topic);
    }

    // 4) Parse the simulation model
    auto model = PySysLinkBase::ModelParser::ParseFromYaml(
        program.get<std::string>("model_yaml"),
        blockFactories,
        blockEventsHandler
    );
    
    model->CheckLinks();
    model->GetOrderedBlocks(); // Reports the algebraic loops, which would also make the sample times impossible to solve
    model->PropagateSampleTimes();

    
    
    auto simOpts = std::make_shared<PySysLinkBase::SimulationOptions>();

    simOpts->startTime = cfg.startTime;
    simOpts->stopTime  = cfg.stopTime;
    simOpts->runInNaturalTime = cfg.runInNaturalTime;
    simOpts->naturalTimeSpeedMultiplier = cfg.naturalTimeSpeedMultiplier;

    simOpts->blockIdsInputOrOutputAndIndexesToLog = cfg.logs;
    simOpts->solversConfiguration = cfg.solversConfiguration;

    simOpts->hdf5FileName = cfg.hdf5FileName;
    simOpts->saveToFileContinuously = cfg.saveToFileContinuously;
    simOpts->saveToVectors = cfg.saveToVectors;
    simOpts->automaticRateTransitions = cfg.automaticRateTransitions;
    simOpts->failOnMixedRateTransition = cfg.failOnMixedRateTransition;
    

    PySysLinkBase::SimulationManager mgr(model, simOpts);
    auto output = mgr.RunSimulation();

    if (cfg.saveToJson) {
        output->WriteJson(cfg.outputJsonFile);
        if (!isSilent) {
            std::cout << "Simulation complete, output written to "
                    << cfg.outputJsonFile << std::endl;
        }
    }
    output->FinishSaving();

    return 0;
}

int main(int argc, char* argv[]) {
    bool isSilent = false;
    try {
        return runMain(argc, argv, isSilent);
    }
    catch (const std::exception &e) {
        reportError(e.what(), isSilent);
        return 1;
    }
}
