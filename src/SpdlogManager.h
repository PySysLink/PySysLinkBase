#ifndef SRC_SPDLOG_MANAGER
#define SRC_SPDLOG_MANAGER

#include <string>
#include <vector>

struct PslLogger;

namespace PySysLinkBase
{
    enum LogLevel
    {
        off,
        error,
        warning,
        verbose,     // Also the debug messages of the topics given to SetTopics
        extraVerbose // Everything
    };

    // The only part of the engine that uses spdlog. It writes the messages of Logging.h to the standard error.
    // If the engine is built without logging, these functions do nothing.
    class SpdlogManager
    {
        public:
        static void ConfigureDefaultLogger();
        static void SetLogLevel(LogLevel logLevel);

        // Each one can be a full topic ("engine/solver"), its name ("solver"), or a component with all its topics ("engine")
        static void SetTopics(const std::vector<std::string>& topics);

        static const std::vector<std::string>& GetEngineTopics();

        // The ones given to SetTopics that are not of the engine, nor of any of the plugins loaded until now
        static std::vector<std::string> GetUnknownTopics();

        // To be given to the plugins, null if the engine is built without logging
        static const PslLogger* GetLogger();
    };
} // namespace PySysLinkBase


#endif /* SRC_SPDLOG_MANAGER */
