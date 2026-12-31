#ifndef SRC_SIMULATION_MODEL
#define SRC_SIMULATION_MODEL

#include <string>
#include <unordered_map>
#include <vector>
#include "ISimulationBlock.h"
#include "PortLink.h"
#include "PortsAndSignalValues/InputPort.h"
#include "PortsAndSignalValues/OutputPort.h"
#include <optional>
#include "IBlockEventsHandler.h"

namespace PySysLinkBase
{
    // The end of the errors of the blocks that are connected and have different solvers
    inline constexpr const char* SOLUTION_FOR_DIFFERENT_SOLVERS =
        "Use the same ContinuousSampleTimeGroup in all the connected blocks, or add a ContinuousToDiscrete and a DiscreteToContinuous block between "
        "the ones that are different, to exchange the signal with a fixed period.";

    class SimulationModel
    {
    public:
        std::vector<std::shared_ptr<ISimulationBlock>> simulationBlocks;
        std::vector<std::shared_ptr<PortLink>> portLinks;
        std::shared_ptr<IBlockEventsHandler> blockEventsHandler;
        
        SimulationModel(std::vector<std::shared_ptr<ISimulationBlock>> simulationBlocks, std::vector<std::shared_ptr<PortLink>> portLinks, std::shared_ptr<IBlockEventsHandler> blockEventsHandler);

        const std::vector<std::shared_ptr<InputPort>> GetConnectedPorts(const std::shared_ptr<ISimulationBlock> originBlock, int outputPortIndex) const;
        const std::pair<std::vector<std::shared_ptr<ISimulationBlock>>, std::vector<int>> GetConnectedBlocks(const std::shared_ptr<ISimulationBlock> originBlock, int outputPortIndex) const;
        const std::shared_ptr<ISimulationBlock> GetOriginBlock(const std::shared_ptr<ISimulationBlock> sinkBlock, int inputPortIndex) const;

        // Blocks in the order in which their outputs have to be computed. The ones that do not need their inputs to
        // compute their outputs are first. Throws if there is an algebraic loop.
        const std::vector<std::shared_ptr<ISimulationBlock>> GetOrderedBlocks() const;

        // Throws if a link uses a port that does not exist, or if there is more than one link to the same input. The
        // inputs without a link are only warnings, they keep their initial value.
        void CheckLinks() const;

        // Copies the outputs of the block to the inputs connected to them
        void PropagateOutputs(const std::shared_ptr<ISimulationBlock>& block);
        
        void PropagateSampleTimes();

    private:
        // For each block, the input ports connected to each output
        std::unordered_map<const ISimulationBlock*, std::vector<std::vector<std::shared_ptr<InputPort>>>> connectedPorts;

        std::string DescribeAlgebraicLoop(const std::vector<std::vector<std::size_t>>& origins, const std::vector<bool>& isOrdered) const;
    };
}

#endif /* SRC_SIMULATION_MODEL */
