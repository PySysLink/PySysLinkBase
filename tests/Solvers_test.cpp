#include <gtest/gtest.h>

#include <cmath>

#include "TestBlocks.h"

using namespace TestBlocks;

struct SolverCase
{
    std::string name;
    std::map<std::string, ConfigurationValue> configuration;
    double tolerance;
};

class SolversTest : public ::testing::TestWithParam<SolverCase> {};

TEST_P(SolversTest, ExponentialDecay)
{
    System system(2.0, GetParam().configuration);
    auto x = system.AddIntegrator("x", 3.0);
    auto derivative = system.AddFunction("derivative", Continuous(), 1, [](const Values& inputs, double) { return -2 * inputs[0]; });
    system.Link(x, derivative);
    system.Link(derivative, x);
    system.Run();
    ASSERT_EQ(x->computed.back().first, 2.0);
    for (const auto& [time, value] : x->computed)
    {
        EXPECT_NEAR(value, 3 * std::exp(-2 * time), 3 * GetParam().tolerance) << "at time " << time;
    }
}

// The derivative depends on several states, and its exact solution keeps the amplitude
TEST_P(SolversTest, Oscillator)
{
    System system(2.0, GetParam().configuration);
    auto position = system.AddIntegrator("position", 1.0);
    auto speed = system.AddIntegrator("speed", 0.0);
    auto force = system.AddFunction("force", Continuous(), 1, [](const Values& inputs, double) { return -inputs[0]; });
    system.Link(speed, position);
    system.Link(position, force);
    system.Link(force, speed);
    system.Run();
    for (const auto& [time, value] : position->computed)
    {
        EXPECT_NEAR(value, std::cos(time), 2 * GetParam().tolerance) << "at time " << time;
    }
}

TEST_P(SolversTest, DerivativeThatDependsOnTime)
{
    System system(2.0, GetParam().configuration);
    auto source = system.AddFunction("source", Continuous(), 0, [](const Values&, double time) { return std::cos(3 * time); });
    auto x = system.AddIntegrator("x", 0.0);
    system.Link(source, x);
    system.Run();
    for (const auto& [time, value] : x->computed)
    {
        EXPECT_NEAR(value, std::sin(3 * time) / 3, 3 * GetParam().tolerance) << "at time " << time;
    }
}

namespace
{
    SolverCase Odeint(const std::string& controlledSolver)
    {
        return {controlledSolver, {{"Type", std::string("odeint")}, {"ControlledSolver", controlledSolver}}, 1e-6};
    }
    SolverCase Euler(const std::string& type)
    {
        return {type, {{"Type", type}, {"FirstTimeStep", 1e-3}}, 2e-3};
    }
}

INSTANTIATE_TEST_SUITE_P(All, SolversTest, ::testing::Values(
    Odeint("runge_kutta_cash_karp54"), Odeint("runge_kutta_dopri5"), Odeint("runge_kutta_fehlberg78"), Odeint("rosenbrock4_controller"),
    Euler("EulerForward"), Euler("EulerBackward")
), [](const auto& info) { return info.param.name; });

TEST(SolverTolerances, TheErrorFollowsTheTolerance)
{
    auto errorWithTolerance = [](double tolerance) {
        System system(5.0, {{"Type", std::string("odeint")}, {"ControlledSolver", std::string("runge_kutta_dopri5")},
                            {"AbsoluteTolerance", tolerance}, {"RelativeTolerance", tolerance}});
        auto x = system.AddIntegrator("x", 1.0);
        auto derivative = system.AddFunction("derivative", Continuous(), 1, [](const Values& inputs, double time) { return -inputs[0] * std::cos(time); });
        system.Link(x, derivative);
        system.Link(derivative, x);
        system.Run();
        return std::abs(x->computed.back().second - std::exp(-std::sin(5.0)));
    };
    EXPECT_LT(errorWithTolerance(1e-10), 1e-9);
    EXPECT_GT(errorWithTolerance(1e-3), errorWithTolerance(1e-10));
}

// A stiff system: the explicit solvers need thousands of steps, and the implicit one only the ones of the slow part
TEST(ImplicitSolver, StiffSystem)
{
    auto stepsWith = [](const std::string& controlledSolver) {
        System system(1.0, {{"Type", std::string("odeint")}, {"ControlledSolver", controlledSolver}});
        auto x = system.AddIntegrator("x", 0.0);
        auto derivative = system.AddFunction("derivative", Continuous(), 1, [](const Values& inputs, double time) { return -1e5 * (inputs[0] - std::sin(time)) + std::cos(time); });
        system.Link(x, derivative);
        system.Link(derivative, x);
        system.Run();
        EXPECT_NEAR(x->computed.back().second, std::sin(1.0), 1e-6);
        return x->computed.size();
    };
    EXPECT_LT(20 * stepsWith("rosenbrock4_controller"), stepsWith("runge_kutta_dopri5"));
}

TEST(SolverConfiguration, UnknownSolversAreReported)
{
    for (const std::map<std::string, ConfigurationValue>& solver : {
        std::map<std::string, ConfigurationValue>{{"Type", std::string("unknown")}},
        std::map<std::string, ConfigurationValue>{{"Type", std::string("odeint")}, {"ControlledSolver", std::string("unknown")}},
        std::map<std::string, ConfigurationValue>{{"Type", std::string("EulerForward")}, {"MaximumTimeStep", 0.0}}})
    {
        System system(1.0, solver);
        system.AddIntegrator("x", 0.0);
        EXPECT_THROW(system.CreateManager(), std::invalid_argument);
    }
}

TEST(SolverConfiguration, MaximumTimeStep)
{
    System system(1.0, {{"Type", std::string("odeint")}, {"ControlledSolver", std::string("runge_kutta_dopri5")}, {"MaximumTimeStep", 0.05}});
    auto x = system.AddIntegrator("x", 0.0);
    system.Run();
    for (std::size_t i = 1; i < x->computed.size(); i++)
    {
        EXPECT_LE(x->computed[i].first - x->computed[i - 1].first, 0.05 + 1e-12);
    }
}
