#include "EulerForwardStepSolver.h"
#include "../Logging.h"

namespace PySysLinkBase
{
    std::tuple<bool, std::vector<double>, double> EulerForwardStepSolver::SolveStep(std::function<std::vector<double>(std::vector<double>, double)> system, std::vector<double> states_0, double currentTime, double timeStep)
    {
        std::vector<double> gradient = system(states_0, currentTime);
        PSL_LOG_DEBUG("engine/solver", "Gradient size: {}", gradient.size());
        for (const auto& value: gradient)
        {
            PSL_LOG_DEBUG("engine/solver", "{}", value);
        }

        std::vector<double> newStates(gradient.size(), 0.0);
        for (int i = 0; i < gradient.size(); i++)
        {
            newStates[i] = states_0[i] + gradient[i] * timeStep;
            PSL_LOG_DEBUG("engine/solver", "New state {}: {}", i, newStates[i]);

        }
        return {true, newStates, timeStep};
    }

} // namespace PySysLinkBase
