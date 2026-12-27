#ifndef SRC_LOGGING
#define SRC_LOGGING

// Log messages of the engine and of the plugins.
//
//     PSL_LOG_DEBUG("engine/solver", "Step with size {} rejected", step);
//
// The topic is "<component>/<name>". The messages are formatted with fmt where they are written, and only if they are going
// to be shown. Then they are given to the engine as plain text, so the plugins do not depend on the logging library of the
// engine.
//
// If PySysLinkBase is built with PYSYSLINK_LOGGING=OFF, PYSYSLINK_LOGGING_DISABLED is defined, the macros do nothing, and
// fmt is not needed.

enum PslLogLevel
{
    PSL_LEVEL_DEBUG = 0,
    PSL_LEVEL_WARNING = 1,
    PSL_LEVEL_ERROR = 2,
    PSL_LEVEL_SILENT = 3
};

// The functions that the engine gives to the plugins. It only has C types, so that the plugins can be built with other
// compilers or versions of the libraries. New members have to be added at the end.
extern "C" struct PslLogger
{
    int level; // The messages with a lower level are never shown
    int (*isEnabled)(int level, const char* topic);
    void (*write)(int level, const char* topic, const char* message);
    void (*registerTopic)(const char* topic); // Makes the topic known, so that it is not reported as wrong if the user asks for it
};

#ifndef PYSYSLINK_LOGGING_DISABLED

#include <fmt/format.h>

namespace PySysLinkBase::Logging
{
    // Without a logger, the messages are ignored
    inline const PslLogger* currentLogger = nullptr;

    inline void SetLogger(const PslLogger* logger)
    {
        currentLogger = logger;
    }

    inline bool IsEnabled(int level, const char* topic)
    {
        return currentLogger && level >= currentLogger->level && currentLogger->isEnabled(level, topic);
    }
}

// The text has to be a literal, it is checked when compiling
#define PSL_LOG(level, topic, text, ...) \
    do \
    { \
        if (PySysLinkBase::Logging::IsEnabled(level, topic)) \
        { \
            PySysLinkBase::Logging::currentLogger->write(level, topic, fmt::format(FMT_STRING(text), ##__VA_ARGS__).c_str()); \
        } \
    } while (false)

// Defines the function that the engine calls to give its logger to a plugin. Use it once in each plugin, out of any namespace.
#define PSL_DEFINE_PLUGIN_LOGGER(topic) \
    extern "C" void RegisterLogger(const PslLogger* logger) \
    { \
        PySysLinkBase::Logging::SetLogger(logger); \
        logger->registerTopic(topic); \
    } \
    static_assert(true, "")

#else

#define PSL_LOG(level, ...) ((void)(level))
#define PSL_DEFINE_PLUGIN_LOGGER(topic) static_assert(true, "")

#endif

#define PSL_LOG_DEBUG(...) PSL_LOG(PSL_LEVEL_DEBUG, __VA_ARGS__)
#define PSL_LOG_WARN(...) PSL_LOG(PSL_LEVEL_WARNING, __VA_ARGS__)
#define PSL_LOG_ERROR(...) PSL_LOG(PSL_LEVEL_ERROR, __VA_ARGS__)

#endif /* SRC_LOGGING */
