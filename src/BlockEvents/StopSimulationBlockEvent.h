#ifndef SRC_BLOCK_EVENTS_STOP_SIMULATION_BLOCK_EVENT
#define SRC_BLOCK_EVENTS_STOP_SIMULATION_BLOCK_EVENT

#include <string>
#include "BlockEvent.h"

namespace PySysLinkBase
{
    // The simulation ends once the current time hit has been processed
    class StopSimulationBlockEvent : public BlockEvent
    {
        public:
        double simulationTime;
        std::string message;
        StopSimulationBlockEvent(double simulationTime, std::string message) : BlockEvent("StopSimulation"), simulationTime(simulationTime), message(message) {}

        ~StopSimulationBlockEvent() = default;
    };
} // namespace PySysLinkBase
#endif /* SRC_BLOCK_EVENTS_STOP_SIMULATION_BLOCK_EVENT */
