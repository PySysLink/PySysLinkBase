#include <gtest/gtest.h>

#include <PySysLinkBase/BlockEvents/StopSimulationBlockEvent.h>

#include <algorithm>
#include <cmath>

#include "TestBlocks.h"

using namespace TestBlocks;

namespace
{
    double Time(const Values&, double time) { return time; }

    void ExpectTimes(const TimedValues& signal, double period, std::size_t number, double start = 0.0)
    {
        ASSERT_EQ(signal.size(), number);
        for (std::size_t i = 0; i < number; i++)
        {
            EXPECT_NEAR(signal[i].first, start + i * period, 1e-12);
        }
    }
}

TEST(DiscreteSimulation, TimeHitsIncludeStartAndStop)
{
    for (const auto& [period, hits] : std::vector<std::pair<double, std::size_t>>{{0.1, 11}, {0.3, 4}, {1.0 / 3, 4}, {0.001, 1001}, {1.0, 2}, {2.0, 1}})
    {
        System system(1.0);
        auto source = system.AddFunction("source", Discrete(period), 0, Time);
        system.Run();
        SCOPED_TRACE(period);
        ExpectTimes(source->computed, period, hits);
    }
}

TEST(DiscreteSimulation, StartTimeIsTheFirstTimeHit)
{
    System system(3.0);
    system.options->startTime = 2.0;
    auto source = system.AddFunction("source", Discrete(0.25), 0, Time);
    system.Run();
    ExpectTimes(source->computed, 0.25, 5, 2.0);
}

// The values of 1.001 and 1 / 3 are not exact in nanoseconds
TEST(DiscreteSimulation, InheritedSampleTimesAreTheOnesOfTheOrigin)
{
    for (const double period : {0.1, 1.0 / 3, 1.001, 1e-10})
    {
        System system(20 * period);
        auto source = system.AddFunction("source", Discrete(period), 0, Time);
        auto inherited = system.AddFunction("inherited", Inherited(), 1, [](const Values& inputs, double) { return inputs[0]; });
        auto sink = system.AddSink("sink");
        system.Link(source, inherited);
        system.Link(inherited, sink);
        system.Run();
        EXPECT_EQ(sink->GetSampleTime()->GetDiscreteSampleTime(), period);
        EXPECT_EQ(sink->computed, source->computed);
        EXPECT_EQ(sink->computed.size(), 21);
    }
}

TEST(DiscreteSimulation, BlocksOfTwoPeriodsInheritTheCommonDivisor)
{
    System system(6.0);
    auto fast = system.AddFunction("fast", Discrete(1.001), 0, Time);
    auto slow = system.AddFunction("slow", Discrete(1.5015), 0, Time);
    auto adder = system.AddFunction("adder", Inherited(), 2, [](const Values& inputs, double) { return inputs[0] + inputs[1]; });
    system.Link(fast, adder, 0);
    system.Link(slow, adder, 1);
    system.Run();
    EXPECT_NEAR(adder->GetSampleTime()->GetDiscreteSampleTime(), 0.5005, 1e-12);
}

TEST(DiscreteSimulation, SamplesOfDifferentPeriodsAtTheSameTimeAreProcessedTogether)
{
    // 3 * 0.1 is not 0.3 with doubles
    System system(3.0);
    auto fast = system.AddFunction("fast", Discrete(0.1), 0, [](const Values&, double time) { return std::round(time * 10); });
    auto slow = system.AddFunction("slow", Discrete(0.3), 1, [](const Values& inputs, double) { return inputs[0]; });
    system.Link(fast, slow);
    system.Run();
    ASSERT_EQ(slow->computed.size(), 11);
    for (std::size_t i = 0; i < slow->computed.size(); i++)
    {
        EXPECT_EQ(slow->computed[i].second, 3 * i);
    }
}

// The time of the last sample can be just below or above the stop time by rounding
TEST(DiscreteSimulation, TheStopTimeIsProcessedOnce)
{
    for (const double startTime : {0.0, 0.1, 1.0 / 3, 2.0})
    {
        for (const double period : {0.1, 0.3, 0.7, 1.0 / 3, 1.0 / 7})
        {
            SCOPED_TRACE(testing::Message() << "start " << startTime << " period " << period);
            System system(startTime + 21 * period);
            system.options->startTime = startTime;
            auto x = system.AddIntegrator("x", 1.0);
            auto sampled = system.AddDelay("sampled", 0.0, Discrete(period));
            system.Link(x, sampled);
            system.Link(sampled, x);
            system.Run();
            ExpectTimes(sampled->computed, period, 22, startTime);
            EXPECT_EQ(sampled->computed.back().first, system.options->stopTime);
            ASSERT_GE(x->computed.size(), 2);
            EXPECT_EQ(x->computed.back().first, system.options->stopTime);
            EXPECT_GT(x->computed.back().first - x->computed[x->computed.size() - 2].first, 1e-9);
        }
    }
}

// The time hits are not stored. With all of them in memory this would need terabytes.
TEST(DiscreteSimulation, LongSimulationsStartImmediately)
{
    System system(1e6);
    auto x = system.AddIntegrator("x", 1.0);
    auto sampled = system.AddDelay("sampled", 0.0, Discrete(1e-6));
    system.Link(x, sampled);
    system.Link(sampled, x);
    auto manager = system.CreateManager();
    while (manager->RunSimulationStep() < 99.5e-6) {}
    ExpectTimes(sampled->computed, 1e-6, 100);
}

TEST(DiscreteSimulation, KnownEventsAtTheSamplesAreTheSameTimeHit)
{
    // The events are the same times as the samples of both periods, with every rounding
    class Events : public Function
    {
        public:
            using Function::Function;
            const std::vector<double> GetKnownEvents(const std::shared_ptr<SampleTime>, double, double) const override
            {
                std::vector<double> events;
                for (int i = 1; i < 30; i++)
                {
                    events.push_back(std::nextafter(i * 0.1, 0.0));
                    events.push_back(std::nextafter(i / 10.0, 10.0));
                }
                return events;
            }
    };

    for (const bool areConnected : {false, true})
    {
        SCOPED_TRACE(areConnected);
        System system(3.0);
        auto source = system.Add(std::make_shared<Events>("source", Continuous(), 0, 1, Time, system.handler));
        auto fast = system.AddDelay("fast", 0.0, Discrete(0.1));
        auto slow = system.AddDelay("slow", 0.0, Discrete(0.3));
        auto discreteSource = system.AddFunction("discreteSource", Discrete(0.1), 0, Time);
        if (areConnected)
        {
            system.Link(source, fast);
            system.Link(source, slow);
        }
        else
        {
            system.Link(discreteSource, fast);
            system.Link(discreteSource, slow);
        }
        system.Run();
        ExpectTimes(fast->computed, 0.1, 31);
        ExpectTimes(slow->computed, 0.3, 11);
        for (std::size_t i = 1; i < source->computed.size(); i++)
        {
            EXPECT_GT(source->computed[i].first - source->computed[i - 1].first, 1e-9);
        }
        for (const auto& sample : fast->computed)
        {
            EXPECT_TRUE(std::any_of(source->computed.begin(), source->computed.end(), [&sample](const auto& hit) { return hit.first == sample.first; }));
        }
    }
}

// A block with periodic events. The output is the time.
class PeriodicEvents : public ::testing::Test
{
    protected:
        class Block : public Function
        {
            public:
                std::vector<PeriodicEvent> events;
                using Function::Function;
                const std::vector<PeriodicEvent> GetPeriodicKnownEvents(const std::shared_ptr<SampleTime>, double) const override { return this->events; }
        };

        static std::shared_ptr<Block> AddBlock(System& system, const std::string& id, const std::vector<PeriodicEvent>& events, int group = 0)
        {
            auto block = system.Add(std::make_shared<Block>(id, Continuous(group), 0, 1, Time, system.handler));
            block->events = events;
            return block;
        }

        // The number of the time hits that are the given time, and that they are not repeated
        static void ExpectTimeHits(const TimedValues& signal, const Values& times)
        {
            for (std::size_t i = 1; i < signal.size(); i++)
            {
                EXPECT_GT(signal[i].first - signal[i - 1].first, 1e-9);
            }
            for (const double time : times)
            {
                EXPECT_EQ(std::count_if(signal.begin(), signal.end(), [time](const auto& hit) { return std::abs(hit.first - time) < 1e-12; }), 1) << time;
            }
        }
};

TEST_F(PeriodicEvents, PulseTrain)
{
    System system(3.0);
    auto source = AddBlock(system, "source", {{0.3, 0.05}, {0.3, 0.15}});
    system.Run();
    Values edges;
    for (int i = 0; i < 10; i++)
    {
        edges.push_back(0.05 + 0.3 * i);
        edges.push_back(0.15 + 0.3 * i);
    }
    ExpectTimeHits(source->computed, edges);
}

TEST_F(PeriodicEvents, DifferentPeriodsAndSamplesAtTheSameTime)
{
    // With the start time, and connected or not to the discrete block
    for (const double startTime : {0.0, 0.1, 2.0})
    {
        for (const bool isConnected : {false, true})
        {
            SCOPED_TRACE(testing::Message() << "start " << startTime << " connected " << isConnected);
            System system(startTime + 3.0);
            system.options->startTime = startTime;
            auto source = AddBlock(system, "source", {{0.1, startTime}, {0.3, startTime}, {0.7, startTime + 0.7}, {0.1, startTime + 0.1}});
            auto sampled = system.AddDelay("sampled", 0.0, Discrete(0.2));
            system.Link(isConnected ? std::shared_ptr<ISimulationBlock>(source) : system.AddFunction("discrete", Discrete(0.2), 0, Time), sampled);
            system.Run();
            Values times;
            for (int i = 0; i <= 30; i++)
            {
                times.push_back(startTime + 0.1 * i);
            }
            ExpectTimeHits(source->computed, times);
            for (const auto& sample : sampled->computed)
            {
                EXPECT_TRUE(std::any_of(source->computed.begin(), source->computed.end(), [&sample](const auto& hit) { return hit.first == sample.first; }));
            }
        }
    }
}

TEST_F(PeriodicEvents, OffsetBeforeAndAfterTheStart)
{
    System system(4.0);
    system.options->startTime = 2.0;
    system.options->solversConfiguration["default"]["FirstTimeStep"] = 10.0;
    auto source = AddBlock(system, "source", {{0.75, 0.0}, {10.0, 3.5}, {1.0, 100.0}});
    system.Run();
    ASSERT_EQ(source->computed.size(), 6);
    const Values expected = {2.0, 2.25, 3.0, 3.5, 3.75, 4.0};
    EXPECT_EQ(Payloads(source->computed), expected);
}

TEST_F(PeriodicEvents, AreNotStored)
{
    System system(1e6);
    auto source = AddBlock(system, "source", {{1e-6, 0.0}, {1e-6, 3e-7}});
    auto manager = system.CreateManager();
    while (manager->RunSimulationStep() < 99.5e-6) {}
    ExpectTimeHits(source->computed, {0.0, 3e-7, 1e-6, 50e-6, 50.3e-6, 99e-6});
}

TEST_F(PeriodicEvents, WrongPeriodsAreReported)
{
    for (const PeriodicEvent event : {PeriodicEvent{0.0, 0.0}, PeriodicEvent{-1.0, 0.0}, PeriodicEvent{INFINITY, 0.0}, PeriodicEvent{NAN, 0.0}, PeriodicEvent{1.0, NAN}})
    {
        System system(1.0);
        AddBlock(system, "source", {event});
        EXPECT_THROW(system.CreateManager(), std::invalid_argument);
    }
}

TEST(DiscreteSimulation, DelaysReadTheirInputsAfterAllTheOutputs)
{
    // The same chain of delays with the blocks in every order
    std::vector<int> order = {0, 1, 2};
    do
    {
        System system(5.0);
        auto source = std::make_shared<Function>("source", Discrete(1.0), 0, 1, Time, system.handler);
        auto first = std::make_shared<Delay>("first", -1.0, Discrete(1.0), system.handler);
        auto second = std::make_shared<Delay>("second", -2.0, Discrete(1.0), system.handler);
        const std::vector<std::shared_ptr<ISimulationBlock>> blocks = {source, first, second};
        for (const int i : order)
        {
            system.Add(blocks[i]);
        }
        system.Link(source, first);
        system.Link(first, second);
        system.Run();
        EXPECT_EQ(Payloads(first->computed), (Values{-1, 0, 1, 2, 3, 4}));
        EXPECT_EQ(Payloads(second->computed), (Values{-2, -1, 0, 1, 2, 3}));
    } while (std::next_permutation(order.begin(), order.end()));
}

TEST(ConstantBlocks, AreComputedOnce)
{
    System system(5.0);
    auto constant = system.AddFunction("constant", Constant(), 0, [](const Values&, double) { return 4.0; });
    auto x = system.AddIntegrator("x", 1.0);
    system.Link(constant, x);
    system.Run();
    EXPECT_EQ(constant->computed.size(), 1);
    EXPECT_NEAR(x->computed.back().second, 21, 1e-6);
}

TEST(ZeroCrossings, TheStepEndsAtTheEvent)
{
    // The integral of a function that jumps at time 1.2345
    System system(3.0);
    auto time = system.AddIntegrator("time", 0.0);
    auto one = system.AddFunction("one", Constant(), 0, [](const Values&, double) { return 1.0; });
    auto jump = system.AddFunction("jump", Continuous(), 1, [](const Values& inputs, double) { return inputs[0] < 1.2345 ? 0.0 : 10.0; });
    jump->zeroCrossing = [](const Values& inputs, double) { return inputs[0] - 1.2345; };
    auto x = system.AddIntegrator("x", 0.0);
    system.Link(one, time);
    system.Link(time, jump);
    system.Link(jump, x);
    system.Run();
    const Values times = Times(x->computed);
    EXPECT_TRUE(std::any_of(times.begin(), times.end(), [](double t) { return std::abs(t - 1.2345) < 2e-6; }));
    EXPECT_NEAR(x->computed.back().second, 10 * (3 - 1.2345), 3e-5);
}

TEST(ZeroCrossings, CanBeDeactivated)
{
    System system(3.0, {{"Type", std::string("odeint")}, {"ControlledSolver", std::string("runge_kutta_dopri5")}, {"ActivateEvents", false}});
    auto source = system.AddFunction("source", Continuous(), 0, Time);
    int evaluations = 0;
    source->zeroCrossing = [&](const Values&, double time) { evaluations++; return time - 1; };
    system.Run();
    EXPECT_EQ(evaluations, 0);
}

TEST(StopEvent, EndsTheSimulationAfterTheTimeHit)
{
    System system(10.0);
    auto handler = system.handler;
    auto source = system.AddFunction("source", Discrete(1.0), 0, [handler](const Values&, double time) {
        if (time == 3.0)
        {
            handler->BlockEventCallback(std::make_shared<StopSimulationBlockEvent>(time, "test"));
        }
        return time;
    });
    auto sink = system.AddSink("sink");
    system.Link(source, sink);
    system.Run();
    EXPECT_EQ(source->computed.back().first, 3.0);
    EXPECT_EQ(sink->computed.back().first, 3.0);
}

class RateTransitions : public ::testing::Test
{
    protected:
        System system{1.0};
        std::shared_ptr<Function> source;
        std::shared_ptr<Delay> delay;

        // A continuous ramp sampled by a discrete block, whose output is integrated
        void SetUp() override
        {
            this->source = this->system.AddFunction("source", Continuous(), 0, Time);
            this->delay = this->system.AddDelay("delay", 0.0, Discrete(0.25));
            auto x = this->system.AddIntegrator("x", 0.0);
            this->system.Link(this->source, this->delay);
            this->system.Link(this->delay, x);
        }
};

TEST_F(RateTransitions, Automatic)
{
    this->system.Run();
    const Values expected = {0, 0, 0.25, 0.5, 0.75};
    ASSERT_EQ(this->delay->computed.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); i++)
    {
        EXPECT_NEAR(this->delay->computed[i].second, expected[i], 1e-12);
    }
    const auto x = std::dynamic_pointer_cast<Integrator>(this->system.blocks[2]);
    EXPECT_NEAR(x->computed.back().second, 0.25 * (0 + 0 + 0.25 + 0.5), 1e-9);
}

TEST_F(RateTransitions, FailWhenTheyAreNotAutomatic)
{
    this->system.options->automaticRateTransitions = false;
    EXPECT_THROW(this->system.CreateManager(), std::invalid_argument);
    this->system.options->failOnMixedRateTransition = false;
    EXPECT_NO_THROW(this->system.CreateManager());
}

class SeveralSolvers : public ::testing::Test
{
    protected:
        System system{1.0};
        std::shared_ptr<Function> constant = this->system.AddFunction("constant", Constant(), 0, [](const Values&, double) { return 1.0; });
        std::shared_ptr<Integrator> first = this->system.AddIntegrator("first", 0.0, 1);
        std::shared_ptr<Integrator> second = this->system.AddIntegrator("second", 0.0, 2);

        void ExpectError(const std::vector<std::string>& texts)
        {
            try
            {
                this->system.CreateManager();
                FAIL() << "Two solvers can not be connected directly";
            }
            catch (const std::invalid_argument& error)
            {
                const std::string message = error.what();
                for (const std::string text : {"ContinuousSampleTimeGroup", "ContinuousToDiscrete", "DiscreteToContinuous"})
                {
                    EXPECT_NE(message.find(text), std::string::npos) << message;
                }
                for (const auto& text : texts)
                {
                    EXPECT_NE(message.find(text), std::string::npos) << message;
                }
            }
        }
};

TEST_F(SeveralSolvers, CanNotBeConnectedDirectly)
{
    this->system.Link(this->constant, this->first);
    this->system.Link(this->first, this->second);
    this->ExpectError({"first", "second"});
}

TEST_F(SeveralSolvers, TheErrorDoesNotDependOnTheOtherBlocks)
{
    this->system.Link(this->constant, this->first);
    this->system.Link(this->first, this->system.AddSink("sink"));
    this->system.Link(this->first, this->second);
    this->ExpectError({"first", "second"});
}

TEST_F(SeveralSolvers, CanNotBeConnectedWithABlockThatInherits)
{
    auto gain = this->system.AddFunction("gain", Inherited(), 1, [](const Values& inputs, double) { return 2 * inputs[0]; });
    this->system.Link(this->constant, this->first);
    this->system.Link(this->first, gain);
    this->system.Link(gain, this->second);
    this->ExpectError({"gain", "second"});
}

TEST_F(SeveralSolvers, ABlockCanNotInheritTwo)
{
    auto adder = this->system.AddFunction("adder", Inherited(), 2, [](const Values& inputs, double) { return inputs[0] + inputs[1]; });
    this->system.Link(this->constant, this->first);
    this->system.Link(this->constant, this->second);
    this->system.Link(this->first, adder, 0);
    this->system.Link(this->second, adder, 1);
    this->ExpectError({"adder", "first", "second"});
}

TEST_F(SeveralSolvers, CanShareAConstantBlock)
{
    this->system.Link(this->constant, this->first);
    this->system.Link(this->constant, this->second);
    this->system.Run();
    EXPECT_NEAR(this->first->computed.back().second, 1.0, 1e-9);
    EXPECT_NEAR(this->second->computed.back().second, 1.0, 1e-9);
}

TEST_F(SeveralSolvers, CanShareADiscreteBlock)
{
    auto counter = this->system.AddFunction("counter", Discrete(0.25), 0, Time);
    this->system.Link(counter, this->first);
    this->system.Link(counter, this->second);
    this->system.Run();
    const double expected = 0.25 * (0 + 0.25 + 0.5 + 0.75);
    EXPECT_NEAR(this->first->computed.back().second, expected, 1e-9);
    EXPECT_NEAR(this->second->computed.back().second, expected, 1e-9);
}

TEST(StepByStep, GivesTheSameResultAsTheFullSimulation)
{
    auto run = [](bool stepByStep) {
        System system(2.0);
        auto x = system.AddIntegrator("x", 1.0);
        auto derivative = system.AddFunction("derivative", Continuous(), 1, [](const Values& inputs, double) { return -inputs[0]; });
        auto sampled = system.AddDelay("sampled", 0.0, Discrete(0.5));
        system.Link(x, derivative);
        system.Link(derivative, x);
        system.Link(x, sampled);
        auto manager = system.CreateManager();
        if (!stepByStep)
        {
            manager->RunSimulation();
        }
        else
        {
            while (manager->RunSimulationStep() < 2.0) {}
            manager->RunSimulationStep(); // The time hit of the end
        }
        return std::make_pair(x->computed, sampled->computed);
    };
    EXPECT_EQ(run(true), run(false));
}

TEST(LoggedSignals, InputsAndOutputs)
{
    System system(1.0);
    system.options->blockIdsInputOrOutputAndIndexesToLog = {{"source", "output", 0}, {"sink", "input", 0}};
    auto source = system.AddFunction("source", Discrete(0.5), 0, Time);
    auto sink = system.AddSink("sink");
    system.Link(source, sink);
    const auto output = system.Run();
    for (const std::string id : {"source/output/0", "sink/input/0"})
    {
        const auto signal = output->signals.at("LoggedSignals").at(id)->TryCastToTyped<double>();
        EXPECT_EQ(signal->times, (Values{0, 0.5, 1}));
        EXPECT_EQ(signal->values, (Values{0, 0.5, 1}));
    }
}

TEST(LoggedSignals, InputWithoutDirectFeedthrough)
{
    // The delay computes its output before the source, but the value of its input is the one of the same time
    System system(1.0);
    system.options->blockIdsInputOrOutputAndIndexesToLog = {{"delay", "input", 0}, {"delay", "output", 0}};
    auto delay = system.AddDelay("delay", -1.0, Discrete(0.5));
    system.Link(system.AddFunction("source", Discrete(0.5), 0, Time), delay);
    const auto output = system.Run();
    const auto& signals = output->signals.at("LoggedSignals");
    EXPECT_EQ(signals.at("delay/input/0")->TryCastToTyped<double>()->values, (Values{0, 0.5, 1}));
    EXPECT_EQ(signals.at("delay/output/0")->TryCastToTyped<double>()->values, (Values{-1, 0, 0.5}));
}

TEST(LoggedSignals, UnknownBlocksAreReported)
{
    System system(1.0);
    system.AddFunction("source", Discrete(0.5), 0, Time);
    system.options->blockIdsInputOrOutputAndIndexesToLog = {{"missing", "output", 0}};
    EXPECT_THROW(system.CreateManager(), std::out_of_range);
}

TEST(DiscreteSimulation, CommonDivisorOfPeriods)
{
    auto inheritedFrom = [](double period1, double period2) {
        System system(10 * period1);
        auto adder = system.AddFunction("adder", Inherited(), 2, Time);
        system.Link(system.AddFunction("first", Discrete(period1), 0, Time), adder, 0);
        system.Link(system.AddFunction("second", Discrete(period2), 0, Time), adder, 1);
        system.CreateManager();
        return adder->GetSampleTime()->GetDiscreteSampleTime();
    };
    EXPECT_EQ(inheritedFrom(0.1, 0.3), 0.1);
    EXPECT_NEAR(inheritedFrom(0.2, 0.3), 0.1, 1e-15);
    EXPECT_NEAR(inheritedFrom(0.5, 1.0 / 3), 1.0 / 6, 1e-15);
    EXPECT_NEAR(inheritedFrom(2e-10, 3e-10), 1e-10, 1e-20);
    EXPECT_THROW(inheritedFrom(1.0, std::sqrt(2.0)), std::runtime_error);
}
