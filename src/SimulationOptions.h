#ifndef SRC_SIMULATION_OPTIONS
#define SRC_SIMULATION_OPTIONS

#include <vector>
#include <utility>
#include <string>
#include <tuple>
#include "ConfigurationValue.h"

namespace PySysLinkBase
{
    class SimulationOptions
    {
        public:
        SimulationOptions() = default;

        double startTime;
        double stopTime;

        bool runInNaturalTime = false;
        double naturalTimeSpeedMultiplier = 1.0;

        std::vector<std::tuple<std::string, std::string, int>> blockIdsInputOrOutputAndIndexesToLog = {};

        std::map<std::string, std::map<std::string, ConfigurationValue>> solversConfiguration;

        std::string hdf5FileName = "";
        bool saveToFileContinuously = false;

        bool saveToVectors = true;

        // For the continuous blocks connected directly to discrete ones, without a rate conversion block in between.
        // When true, the solver stops at the time hits of the discrete block, as with a conversion block.
        bool automaticRateTransitions = true;
        // Only used when automaticRateTransitions is false. When this is also false, the simulation runs without the
        // solver knowing about those time hits, so the result depends on the steps that it takes.
        bool failOnMixedRateTransition = true;
    };
} // namespace PySysLinkBase


#endif /* SRC_SIMULATION_OPTIONS */
