#include "SpdlogManager.h"
#include "Logging.h"

namespace PySysLinkBase
{
    const std::vector<std::string>& SpdlogManager::GetEngineTopics()
    {
        static const std::vector<std::string> topics = {
            "engine/parsing", "engine/plugins", "engine/sample-times", "engine/loop", "engine/solver", "engine/events", "engine/signals", "engine/output"};
        return topics;
    }
} // namespace PySysLinkBase

#ifndef PYSYSLINK_LOGGING_DISABLED

#include <algorithm>

// With their sizes, as some versions of fmt can not calculate them in a constant expression
#define SPDLOG_LEVEL_NAMES { {"TRACE", 5}, {"DEBUG", 5}, {"INFO", 4}, {"WARN", 4}, {"ERROR", 5}, {"CRITICAL", 8}, {"OFF", 3} }
#include "spdlog/spdlog.h"
#include "spdlog/pattern_formatter.h"
#include "spdlog/sinks/ansicolor_sink.h"

namespace PySysLinkBase
{
    namespace
    {
        std::shared_ptr<spdlog::logger> output;
        bool isEverythingEnabled = false;
        std::vector<std::string> enabledTopics;
        std::vector<std::string> pluginTopics;

        bool Matches(const std::string& filter, const std::string& topic)
        {
            const std::size_t separator = topic.find('/');
            return filter == topic ||
                (separator != std::string::npos && (filter == topic.substr(0, separator) || filter == topic.substr(separator + 1)));
        }

        int IsEnabled(int level, const char* topic)
        {
            return level != PSL_LEVEL_DEBUG || isEverythingEnabled ||
                std::any_of(enabledTopics.begin(), enabledTopics.end(), [&](const std::string& filter) { return Matches(filter, topic); });
        }

        void Write(int level, const char* topic, const char* message)
        {
            const auto spdlogLevel = level == PSL_LEVEL_DEBUG ? spdlog::level::debug : level == PSL_LEVEL_WARNING ? spdlog::level::warn : spdlog::level::err;
            output->log(spdlogLevel, "[{}] {}", topic, message);
        }

        void RegisterTopic(const char* topic)
        {
            pluginTopics.push_back(topic);
        }

        PslLogger logger = {PSL_LEVEL_WARNING, &IsEnabled, &Write, &RegisterTopic};
    }

    void SpdlogManager::ConfigureDefaultLogger()
    {
        if (!output)
        {
            // The same sink and end of line in all the systems. The default ones of Windows do not follow the redirections of stderr.
            output = std::make_shared<spdlog::logger>("pysyslink", std::make_shared<spdlog::sinks::ansicolor_stderr_sink_mt>());
            output->set_level(spdlog::level::debug); // The messages are already filtered
            output->set_formatter(std::make_unique<spdlog::pattern_formatter>("%H:%M:%S.%e %^%-5l%$ %v", spdlog::pattern_time_type::local, "\n"));
        }
        Logging::SetLogger(&logger);
    }

    void SpdlogManager::SetLogLevel(LogLevel logLevel)
    {
        isEverythingEnabled = logLevel == LogLevel::extraVerbose;
        logger.level = logLevel == LogLevel::off ? PSL_LEVEL_SILENT :
            logLevel == LogLevel::error ? PSL_LEVEL_ERROR :
            logLevel == LogLevel::warning ? PSL_LEVEL_WARNING : PSL_LEVEL_DEBUG;
    }

    void SpdlogManager::SetTopics(const std::vector<std::string>& topics)
    {
        enabledTopics = topics;
    }

    std::vector<std::string> SpdlogManager::GetUnknownTopics()
    {
        std::vector<std::string> unknownTopics;
        for (const auto& filter : enabledTopics)
        {
            const auto matches = [&](const std::string& topic) { return Matches(filter, topic); };
            if (std::none_of(GetEngineTopics().begin(), GetEngineTopics().end(), matches) &&
                std::none_of(pluginTopics.begin(), pluginTopics.end(), matches))
            {
                unknownTopics.push_back(filter);
            }
        }
        return unknownTopics;
    }

    const PslLogger* SpdlogManager::GetLogger()
    {
        return &logger;
    }
} // namespace PySysLinkBase

#else

namespace PySysLinkBase
{
    void SpdlogManager::ConfigureDefaultLogger() {}
    void SpdlogManager::SetLogLevel(LogLevel) {}
    void SpdlogManager::SetTopics(const std::vector<std::string>&) {}
    std::vector<std::string> SpdlogManager::GetUnknownTopics() { return {}; }
    const PslLogger* SpdlogManager::GetLogger() { return nullptr; }
} // namespace PySysLinkBase

#endif
