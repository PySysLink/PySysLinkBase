#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

#include <PySysLinkBase/Logging.h>
#include <PySysLinkBase/SpdlogManager.h>

using namespace PySysLinkBase;

namespace
{
    int evaluations = 0;

    [[maybe_unused]] int Evaluate()
    {
        return ++evaluations;
    }

    class Logging : public testing::Test
    {
        protected:
            void SetUp() override
            {
                evaluations = 0;
                SpdlogManager::ConfigureDefaultLogger();
            }

            void TearDown() override
            {
                SpdlogManager::SetTopics({});
                SpdlogManager::SetLogLevel(LogLevel::off);
            }

            // The messages of all the levels, some of them in two topics
            static std::string GetOutput(LogLevel level, const std::vector<std::string>& topics = {})
            {
                SpdlogManager::SetTopics(topics);
                SpdlogManager::SetLogLevel(level);
                testing::internal::CaptureStderr();
                PSL_LOG_DEBUG("engine/solver", "solver debug {}", Evaluate());
                PSL_LOG_DEBUG("plugin/test", "plugin debug");
                PSL_LOG_WARN("engine/solver", "a warning");
                PSL_LOG_ERROR("engine/solver", "an error");
                return testing::internal::GetCapturedStderr();
            }
    };

    bool Contains(const std::string& text, const std::string& part)
    {
        return text.find(part) != std::string::npos;
    }
}

#ifdef PYSYSLINK_LOGGING_DISABLED

TEST_F(Logging, Disabled)
{
    EXPECT_EQ(GetOutput(LogLevel::extraVerbose), "");
    EXPECT_EQ(evaluations, 0);
    EXPECT_EQ(SpdlogManager::GetLogger(), nullptr);
}

#else

TEST_F(Logging, Levels)
{
    EXPECT_EQ(GetOutput(LogLevel::off), "");

    const std::string errors = GetOutput(LogLevel::error);
    EXPECT_TRUE(Contains(errors, "ERROR [engine/solver] an error\n")) << errors;
    EXPECT_FALSE(Contains(errors, "a warning")) << errors;

    const std::string warnings = GetOutput(LogLevel::warning);
    EXPECT_TRUE(Contains(warnings, "an error")) << warnings;
    EXPECT_TRUE(Contains(warnings, "WARN  [engine/solver] a warning\n")) << warnings;
    EXPECT_FALSE(Contains(warnings, "debug")) << warnings;
    EXPECT_EQ(evaluations, 0) << "The arguments of the messages that are not shown must not be evaluated";

    const std::string all = GetOutput(LogLevel::extraVerbose);
    EXPECT_TRUE(Contains(all, "DEBUG [engine/solver] solver debug 1\n")) << all;
    EXPECT_TRUE(Contains(all, "DEBUG [plugin/test] plugin debug\n")) << all;
}

TEST_F(Logging, Topics)
{
    for (const std::string topic : {"engine/solver", "engine", "solver"})
    {
        const std::string text = GetOutput(LogLevel::verbose, {"other", topic});
        EXPECT_TRUE(Contains(text, "solver debug")) << topic;
        EXPECT_FALSE(Contains(text, "plugin debug")) << topic;
        EXPECT_TRUE(Contains(text, "a warning")) << topic;
    }
    EXPECT_FALSE(Contains(GetOutput(LogLevel::verbose, {"solve", "engine/", "events"}), "debug"));
    EXPECT_FALSE(Contains(GetOutput(LogLevel::warning, {"solver"}), "debug"));
}

TEST_F(Logging, UnknownTopics)
{
    SpdlogManager::SetTopics({"solver", "new_plugin", "wrong"});
    EXPECT_EQ(SpdlogManager::GetUnknownTopics(), (std::vector<std::string>{"new_plugin", "wrong"}));
    SpdlogManager::GetLogger()->registerTopic("plugin/new_plugin");
    EXPECT_EQ(SpdlogManager::GetUnknownTopics(), (std::vector<std::string>{"wrong"}));
}

#endif
