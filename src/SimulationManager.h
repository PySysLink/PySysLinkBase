#ifndef SRC_SIMULATION_MANAGER
#define SRC_SIMULATION_MANAGER

#include "SimulationModel.h"
#include "SimulationOptions.h"
#include "ContinuousAndOde/BasicOdeSolver.h"
#include "ContinuousAndOde/IOdeStepSolver.h"
#include "SimulationOutput.h"
#include "BlockEvents/ValueUpdateBlockEvent.h"

#include <map>
#include <tuple>
#include <unordered_map>
#include <functional>

namespace PySysLinkBase
{
    class SimulationManager
    {
        public:
        SimulationManager(std::shared_ptr<SimulationModel> simulationModel, std::shared_ptr<SimulationOptions> simulationOptions);
        std::shared_ptr<SimulationOutput> RunSimulation();

        double RunSimulationStep();
        std::shared_ptr<SimulationOutput> GetSimulationOutput();

        private:
        bool hasRunFullSimulation = false;
        bool isRunningStepByStep = false;
        bool isFirstStepDone = false;
        std::vector<std::shared_ptr<SampleTime>> nextSampleTimesToProcess = {};
        std::size_t nextDiscreteTimeHitIndex = 0;
        bool isStopRequested = false;

        struct BlockToProcess
        {
            std::shared_ptr<ISimulationBlock> block;
            std::vector<std::shared_ptr<SampleTime>> sampleTimes; // More than one for the multirate blocks
            // The ones at each side of the block, null if constant or not specified by a multirate block
            std::shared_ptr<SampleTime> inputSampleTime = nullptr;
            std::shared_ptr<SampleTime> outputSampleTime = nullptr;
        };
        std::vector<BlockToProcess> freeSourcesToProcess = {};
        std::vector<BlockToProcess> otherBlocksToProcess = {};

        // The blocks with a time hit in a combination of simultaneous sample times, with only those sample times. In the
        // same order as in the lists of all the blocks.
        struct TimeHitBlocks
        {
            std::vector<BlockToProcess> freeSources;
            std::vector<BlockToProcess> otherBlocks;
        };
        // Filled the first time that each combination has a time hit, to not go through all the blocks in every time hit
        std::map<std::vector<std::shared_ptr<SampleTime>>, TimeHitBlocks> blocksForEachSampleTimeCombination = {};
        const TimeHitBlocks& GetBlocksInSampleTimes(const std::vector<std::shared_ptr<SampleTime>>& sampleTimes);

        void ClassifyBlocks(std::vector<std::shared_ptr<PySysLinkBase::ISimulationBlock>> orderedBlocks, 
                            std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>>& blocksForEachDiscreteSampleTime,
                            std::vector<std::shared_ptr<ISimulationBlock>>& blocksWithConstantSampleTime,
                            std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>>& blocksForEachContinuousSampleTimeGroup);
    
        void ProcessBlock(std::shared_ptr<SimulationModel> simulationModel, std::shared_ptr<ISimulationBlock> block, std::shared_ptr<SampleTime> sampleTime, double currentTime, bool isMinorStep=false);

        void GetTimeHitsToSampleTimes(std::shared_ptr<SimulationOptions> simulationOptions, std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>> blocksForEachDiscreteSampleTime);

        // Sets currentTime and nextSampleTimesToProcess to the next time hit. Returns false when there are no more.
        bool AdvanceToNextTimeHit();
        std::vector<double> GetTimeHitsOfSamplePeriod(double samplePeriod) const;
        // Makes the solvers stop at the time hits of the discrete blocks that share signals with the continuous ones
        void AddDiscreteTimeHitsToSolvers();
        // Warns about a link between a continuous and a discrete block, or throws, depending on the options
        void ReportMixedRateLink(const PortLink& link, bool isOriginContinuous, double samplePeriod) const;


        std::map<std::shared_ptr<SampleTime>, std::shared_ptr<BasicOdeSolver>> odeSolversForEachContinuousSampleTimeGroup;

        std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>> blocksForEachDiscreteSampleTime;
        std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>> blocksForEachContinuousSampleTimeGroup;
        std::vector<std::shared_ptr<ISimulationBlock>> blocksWithConstantSampleTime;

        std::map<double, std::vector<std::shared_ptr<SampleTime>>> timeHitsToSampleTimes;
        std::vector<double> timeHits;
        double currentTime;

        std::shared_ptr<SimulationModel> simulationModel;
        std::shared_ptr<SimulationOptions> simulationOptions;

        std::shared_ptr<SimulationOutput> simulationOutput;

        void ValueUpdateBlockEventCallback(const std::shared_ptr<ValueUpdateBlockEvent> blockEvent);

        void LogSignalInputReadCallback(const std::string blockId, const std::vector<std::shared_ptr<PySysLinkBase::InputPort>> inputPorts, int inputPortIndex, std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime);
        void LogSignalOutputUpdateCallback(const std::string blockId, const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>> outputPorts, int outputPortIndex, std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime);
        void UpdateConfigurationValueCallback(const std::string blockId, const std::string keyName, ConfigurationValue value);

        std::unordered_map<const Port*, const Port*> portToLogInToAvoidRepetition = {};
        std::unordered_map<const Port*, std::pair<std::string, int>> loggedPortToCorrespondentBlockIdAndOutputPortIndex = {};

        std::vector<std::shared_ptr<PySysLinkBase::ISimulationBlock>> orderedBlocks;

        // For the blocks with any of the sample times, first the outputs of all of them and then their states
        void ProcessBlocksInSampleTimes(const std::vector<std::shared_ptr<SampleTime>>& sampleTimes);
        void StartSimulation();
        void ProcessTimeHit(double time, const std::vector<std::shared_ptr<SampleTime>>& sampleTimesToProcess);

        std::vector<std::shared_ptr<ISimulationBlock>> simulationBlocksForceOutputUpdate = {};
    };
}

#endif /* SRC_SIMULATION_MANAGER */
