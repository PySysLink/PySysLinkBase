#ifndef SRC_SIMULATION_MANAGER
#define SRC_SIMULATION_MANAGER

#include "SimulationModel.h"
#include "SimulationOptions.h"
#include "ContinuousAndOde/BasicOdeSolver.h"
#include "ContinuousAndOde/IOdeStepSolver.h"
#include "SimulationOutput.h"
#include "BlockEvents/ValueUpdateBlockEvent.h"

#include <cstdint>
#include <map>
#include <set>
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

        // The time hits of a discrete sample time. Only the next one is stored, and it is computed from the number of the
        // sample instead of adding the period to the last one, to not accumulate the rounding.
        struct DiscreteTimeHits
        {
            double samplePeriod;
            std::int64_t lastSample;
            std::int64_t nextSample;
            double nextTimeHit; // Infinity when there are no more
        };
        std::map<std::shared_ptr<SampleTime>, DiscreteTimeHits> discreteTimeHits;
        void InitializeDiscreteTimeHits();
        double GetTimeHitOfSample(const DiscreteTimeHits& timeHits, std::int64_t sample) const;
        void SetNextSample(DiscreteTimeHits& timeHits, std::int64_t sample) const;
        // Multiples of different periods can be the same time with different rounding. Gives the same value for all of them,
        // so they can be compared exactly. The times that are not a discrete time hit are not changed.
        double AlignToDiscreteTimeHits(double time) const;

        // Sets currentTime and nextSampleTimesToProcess to the next time hit. Returns false when there are no more.
        bool AdvanceToNextTimeHit();
        // The discrete sample times that share signals with each continuous one. The solver stops at their time hits.
        std::map<std::shared_ptr<SampleTime>, std::set<std::shared_ptr<SampleTime>>> connectedDiscreteSampleTimes;
        void FindConnectedDiscreteSampleTimes();
        double GetNextConnectedDiscreteTimeHit(const std::shared_ptr<SampleTime>& continuousSampleTime) const;
        // Throws if the link connects two continuous blocks with different solvers
        void CheckSolversOfLink(const PortLink& link, const std::shared_ptr<SampleTime>& originSampleTime, const std::shared_ptr<SampleTime>& sinkSampleTime) const;
        // Warns about a link between a continuous and a discrete block, or throws, depending on the options
        void ReportMixedRateLink(const PortLink& link, bool isOriginContinuous, double samplePeriod) const;


        std::map<std::shared_ptr<SampleTime>, std::shared_ptr<BasicOdeSolver>> odeSolversForEachContinuousSampleTimeGroup;

        std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>> blocksForEachDiscreteSampleTime;
        std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>> blocksForEachContinuousSampleTimeGroup;
        std::vector<std::shared_ptr<ISimulationBlock>> blocksWithConstantSampleTime;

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
