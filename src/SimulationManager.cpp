#include "SimulationManager.h"
#include "Logging.h"
#include <thread>
#include <chrono>
#include "ContinuousAndOde/BasicOdeSolver.h"
#include "PortsAndSignalValues/SignalValue.h"
#include "ContinuousAndOde/EulerForwardStepSolver.h"
#include "ContinuousAndOde/OdeintStepSolver.h"
#include "ContinuousAndOde/SolverFactory.h"
#include "TimeComparison.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <set>
#include <sstream>
#include <iostream>
#include <cmath>

namespace PySysLinkBase
{
    SimulationManager::SimulationManager(std::shared_ptr<SimulationModel> simulationModel, std::shared_ptr<SimulationOptions> simulationOptions)
                                        : simulationModel(simulationModel), simulationOptions(simulationOptions)
    {
        this->orderedBlocks = simulationModel->GetOrderedBlocks();
        
        this->blocksForEachDiscreteSampleTime = {};
        this->blocksForEachContinuousSampleTimeGroup = {};
        this->blocksWithConstantSampleTime = {};
        
        this->ClassifyBlocks(orderedBlocks, blocksForEachDiscreteSampleTime, blocksWithConstantSampleTime, blocksForEachContinuousSampleTimeGroup);
        PSL_LOG_DEBUG("engine/sample-times", "Different discrete sample times: {}", blocksForEachDiscreteSampleTime.size());
        PSL_LOG_DEBUG("engine/sample-times", "Blocks with constant sample time: {}", blocksWithConstantSampleTime.size());
        PSL_LOG_DEBUG("engine/sample-times", "Different continuous sample times: {}", blocksForEachContinuousSampleTimeGroup.size());

        for (std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>>::iterator iter = blocksForEachContinuousSampleTimeGroup.begin(); iter != blocksForEachContinuousSampleTimeGroup.end(); ++iter)
        {
            std::shared_ptr<IOdeStepSolver> odeStepSolver;
            std::string selectedKey = "default";            
            if (this->simulationOptions->solversConfiguration.find(std::to_string(iter->first->GetContinuousSampleTimeGroup())) == this->simulationOptions->solversConfiguration.end())
            {
                if (this->simulationOptions->solversConfiguration.find("default") == this->simulationOptions->solversConfiguration.end())
                {
                    throw std::invalid_argument("Solver for continuous sample time " + std::to_string(iter->first->GetContinuousSampleTimeGroup()) + " not found in configuration, and no default solver was provided.");
                }
                else
                {
                    PSL_LOG_DEBUG("engine/solver", "Solver for continuous sample time {} not found in configuration, using default solver.", iter->first->GetContinuousSampleTimeGroup());
                    selectedKey = "default";
                }
            }
            else
            {
                selectedKey = std::to_string(iter->first->GetContinuousSampleTimeGroup());
            }

            double firstTimeStep = 1e-6;
            try
            {
                firstTimeStep = ConfigurationValueManager::TryGetConfigurationValue<double>("FirstTimeStep", this->simulationOptions->solversConfiguration[selectedKey]);
            }
            catch (std::out_of_range const& ex)
            {
                PSL_LOG_DEBUG("engine/solver", "First time step not found in configuration, using default value: {}", firstTimeStep);
            }

            bool activateEvents = true;
            try
            {
                activateEvents = ConfigurationValueManager::TryGetConfigurationValue<bool>("ActivateEvents", this->simulationOptions->solversConfiguration[selectedKey]);
            }
            catch (std::out_of_range const& ex)
            {
                PSL_LOG_DEBUG("engine/solver", "Activate events not found in configuration, using default value: {}", activateEvents);
            }
            
            double eventTolerance = 1e-6;
            try
            {
                eventTolerance = ConfigurationValueManager::TryGetConfigurationValue<double>("EventTolerance", this->simulationOptions->solversConfiguration[selectedKey]);
            }
            catch (std::out_of_range const& ex)
            {
                PSL_LOG_DEBUG("engine/solver", "Event tolerance not found in configuration, using default value: {}", eventTolerance);
            }

            double maximumTimeStep = std::numeric_limits<double>::infinity();
            try
            {
                maximumTimeStep = ConfigurationValueManager::TryGetConfigurationValue<double>("MaximumTimeStep", this->simulationOptions->solversConfiguration[selectedKey]);
            }
            catch (std::out_of_range const& ex)
            {
                PSL_LOG_DEBUG("engine/solver", "Maximum time step not found in configuration, the step is not limited");
            }
            if (!(maximumTimeStep > 0))
            {
                throw std::invalid_argument("MaximumTimeStep must be greater than 0.");
            }

            odeStepSolver = SolverFactory::CreateOdeStepSolver(this->simulationOptions->solversConfiguration[selectedKey]);

            std::shared_ptr<BasicOdeSolver> odeSolver = std::make_shared<BasicOdeSolver>(odeStepSolver, this->simulationModel, iter->second, iter->first, this->simulationOptions, firstTimeStep, activateEvents, eventTolerance, maximumTimeStep);
            this->odeSolversForEachContinuousSampleTimeGroup.insert({iter->first, odeSolver});
        }

        this->InitializeDiscreteTimeHits();
        this->FindConnectedDiscreteSampleTimes();

        this->simulationOutput = std::make_shared<SimulationOutput>(simulationOptions->saveToVectors, simulationOptions->saveToFileContinuously, simulationOptions->hdf5FileName);
        this->simulationModel->blockEventsHandler->RegisterValueUpdateBlockEventCallback(std::bind(&SimulationManager::ValueUpdateBlockEventCallback, this, std::placeholders::_1));
        this->simulationModel->blockEventsHandler->RegisterStopSimulationBlockEventCallback([this](std::shared_ptr<StopSimulationBlockEvent> blockEvent) {
            PSL_LOG_WARN("engine/loop", "Simulation stopped at {} s: {}", blockEvent->simulationTime, blockEvent->message);
            this->isStopRequested = true;
        });

        for (const auto& blockIdInputOrOutputAndIndexToLog : simulationOptions->blockIdsInputOrOutputAndIndexesToLog)
        {
            std::string blockId = std::get<0>(blockIdInputOrOutputAndIndexToLog);
            std::string inputOrOutput = std::get<1>(blockIdInputOrOutputAndIndexToLog);
            int outputIndex = std::get<2>(blockIdInputOrOutputAndIndexToLog);
            std::shared_ptr<ISimulationBlock> block = ISimulationBlock::FindBlockById(blockId, this->simulationModel->simulationBlocks);
            if (inputOrOutput == "input")
            {
                block->RegisterReadInputsCallbacks(std::bind(&SimulationManager::LogSignalInputReadCallback, this, std::placeholders::_1, std::placeholders::_2, outputIndex, std::placeholders::_3, std::placeholders::_4));
            }
            else if (inputOrOutput == "output")
            {
                block->RegisterCalculateOutputCallbacks(std::bind(&SimulationManager::LogSignalOutputUpdateCallback, this, std::placeholders::_1, std::placeholders::_2, outputIndex, std::placeholders::_3, std::placeholders::_4));
            }
            else
            {
                PSL_LOG_ERROR("engine/signals", "Invalid input or output type in signal log configuration: {}", inputOrOutput);
            }        
        }

        for (const auto& block : this->simulationModel->simulationBlocks)
        {
            block->RegisterUpdateConfigurationValueCallbacks(std::bind(&SimulationManager::UpdateConfigurationValueCallback, this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3));
        }
    }

    void SimulationManager::LogSignalOutputUpdateCallback(const std::string blockId, const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>> outputPorts, int outputPortIndex, std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime)
    {
        std::string signalId = blockId + "/output/" + std::to_string(outputPortIndex);
        this->simulationOutput->InsertUnknownValue("LoggedSignals", signalId, outputPorts[outputPortIndex]->GetValue(), currentTime);
    }

    void SimulationManager::LogSignalInputReadCallback(const std::string blockId, const std::vector<std::shared_ptr<PySysLinkBase::InputPort>> inputPorts, int inputPortIndex, std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime)
    {
        std::string signalId = blockId + "/input/" + std::to_string(inputPortIndex);
        this->simulationOutput->InsertUnknownValue("LoggedSignals", signalId, inputPorts[inputPortIndex]->GetValue(), currentTime);
    }

    void SimulationManager::ValueUpdateBlockEventCallback(const std::shared_ptr<ValueUpdateBlockEvent> blockEvent)
    {
        std::string eventValueId = blockEvent->valueId;
        int firstFinding = eventValueId.find("/");
        int secondFinding = eventValueId.find("/", firstFinding + 1);
        std::string valueEventType = eventValueId.substr(firstFinding + 1, secondFinding - firstFinding - 1);
        std::string displayId = eventValueId.substr(secondFinding + 1, eventValueId.size() - secondFinding - 1);
        PSL_LOG_DEBUG("engine/signals", "Value update event type: {}", valueEventType);
        PSL_LOG_DEBUG("engine/signals", "Display id: {}", displayId);

        this->simulationOutput->InsertFullySupportedValue("Displays", displayId, blockEvent->value, currentTime);
    }

    void SimulationManager::UpdateConfigurationValueCallback(const std::string blockId, const std::string keyName, ConfigurationValue value)
    {
        std::shared_ptr<ISimulationBlock> block = ISimulationBlock::FindBlockById(blockId, this->simulationModel->simulationBlocks);
        this->simulationBlocksForceOutputUpdate.push_back(block);
    }


    void SimulationManager::ClassifyBlocks(std::vector<std::shared_ptr<PySysLinkBase::ISimulationBlock>> orderedBlocks, 
                                            std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>>& blocksForEachDiscreteSampleTime,
                                            std::vector<std::shared_ptr<ISimulationBlock>>& blocksWithConstantSampleTime,
                                            std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>>& blocksForEachContinuousSampleTimeGroup)
    {
        auto insertBlockInDiscreteSampleTime = [](const std::shared_ptr<ISimulationBlock> block, std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>>& blocksForEachDiscreteSampleTime, std::shared_ptr<SampleTime> multirateSampleTime=nullptr) -> void {
            bool isAlreadyOnDiscreteSampleTimes = false;
            std::shared_ptr<SampleTime> currentSampleTime;

            std::shared_ptr<SampleTime> keySampleTime;
            if (multirateSampleTime == nullptr)
            {
                keySampleTime = block->GetSampleTime();
            }
            else
            {
                keySampleTime = multirateSampleTime;
            }

            for (std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>>::iterator iter = blocksForEachDiscreteSampleTime.begin(); iter != blocksForEachDiscreteSampleTime.end(); ++iter)
            {
                if (iter->first->GetDiscreteSampleTime() == keySampleTime->GetDiscreteSampleTime())
                {
                    isAlreadyOnDiscreteSampleTimes = true;
                    currentSampleTime = iter->first;
                    break;
                }
            }

            if (!isAlreadyOnDiscreteSampleTimes)
            {
                blocksForEachDiscreteSampleTime.insert({keySampleTime, std::vector<std::shared_ptr<ISimulationBlock>>({block})});
            }
            else
            {
                blocksForEachDiscreteSampleTime[currentSampleTime].push_back(block);
            }
        };

        auto insertBlockInContinuousSampleTime = [](const std::shared_ptr<ISimulationBlock> block, std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>>& blocksForEachContinuousSampleTimeGroup, std::shared_ptr<SampleTime> multirateSampleTime=nullptr) -> void {
            PSL_LOG_DEBUG("engine/sample-times", "Block with continuous sample time: {}", block->GetId());

            bool isAlreadyOnContinuousSampleTimes = false;
            std::shared_ptr<SampleTime> currentSampleTime;

            std::shared_ptr<SampleTime> keySampleTime;
            if (multirateSampleTime == nullptr)
            {
                keySampleTime = block->GetSampleTime();
            }
            else
            {
                keySampleTime = multirateSampleTime;
            }

            for (std::map<std::shared_ptr<SampleTime>, std::vector<std::shared_ptr<ISimulationBlock>>>::iterator iter = blocksForEachContinuousSampleTimeGroup.begin(); iter != blocksForEachContinuousSampleTimeGroup.end(); ++iter)
            {
                if (iter->first->GetContinuousSampleTimeGroup() == keySampleTime->GetContinuousSampleTimeGroup())
                {
                    isAlreadyOnContinuousSampleTimes = true;
                    currentSampleTime = iter->first;
                    break;
                }
            }

            if (!isAlreadyOnContinuousSampleTimes)
            {
                PSL_LOG_DEBUG("engine/sample-times", "Inserting onto dict");

                blocksForEachContinuousSampleTimeGroup.insert({keySampleTime, std::vector<std::shared_ptr<ISimulationBlock>>({block})});
            } else {
                PSL_LOG_DEBUG("engine/sample-times", "Seems to be in dict, push back");

                blocksForEachContinuousSampleTimeGroup[currentSampleTime].push_back(block);
            }
        };

        auto findSampleTime = [](const auto& blocksForEachSampleTime, const std::shared_ptr<SampleTime>& sampleTime) -> std::shared_ptr<SampleTime> {
            for (const auto& [candidate, blocks] : blocksForEachSampleTime)
            {
                if (sampleTime->GetSampleTimeType() == SampleTimeType::discrete ? candidate->GetDiscreteSampleTime() == sampleTime->GetDiscreteSampleTime()
                                                                                : candidate->GetContinuousSampleTimeGroup() == sampleTime->GetContinuousSampleTimeGroup())
                {
                    return candidate;
                }
            }
            throw std::logic_error("Sample time not found.");
        };

        for (const auto& block : orderedBlocks)
        {
            PSL_LOG_DEBUG("engine/sample-times", "Block {} has sample time {}", block->GetId(), SampleTime::SampleTimeTypeString(block->GetSampleTime()->GetSampleTimeType()));
            if (block->GetSampleTime()->GetSampleTimeType() == SampleTimeType::discrete)
            {
                insertBlockInDiscreteSampleTime(block, blocksForEachDiscreteSampleTime);
            }
            else if (block->GetSampleTime()->GetSampleTimeType() == SampleTimeType::continuous)
            {
                insertBlockInContinuousSampleTime(block, blocksForEachContinuousSampleTimeGroup);
            }
            else if (block->GetSampleTime()->GetSampleTimeType() == SampleTimeType::constant)
            {
                blocksWithConstantSampleTime.push_back(block);
            }
            else if (block->GetSampleTime()->GetSampleTimeType() == SampleTimeType::multirate)
            {
                for (const auto& sampleTime : block->GetSampleTime()->GetMultirateSampleTimes())
                {
                    if (sampleTime->GetSampleTimeType() == SampleTimeType::discrete)
                    {
                        insertBlockInDiscreteSampleTime(block, blocksForEachDiscreteSampleTime, sampleTime);
                    }
                    else if (sampleTime->GetSampleTimeType() == SampleTimeType::continuous)
                    {
                        insertBlockInContinuousSampleTime(block, blocksForEachContinuousSampleTimeGroup, sampleTime);
                    }
                    else if (sampleTime->GetSampleTimeType() == SampleTimeType::constant)
                    {
                        blocksWithConstantSampleTime.push_back(block);
                    }
                    else
                    {
                        throw std::invalid_argument("Sample time of type " + SampleTime::SampleTimeTypeString(sampleTime->GetSampleTimeType()) + " should not be in simulation manager, for block " + block->GetDescription() + ".");
                    }
                }
            }
            else
            {
                throw std::invalid_argument("Sample time of type " + SampleTime::SampleTimeTypeString(block->GetSampleTime()->GetSampleTimeType()) + " should not be in simulation manager, for block " + block->GetDescription() + ".");
            }

            BlockToProcess blockToProcess{block, {}};
            const bool isMultirate = block->GetSampleTime()->GetSampleTimeType() == SampleTimeType::multirate;
            const auto blockSampleTimes = isMultirate ? block->GetSampleTime()->GetMultirateSampleTimes() : std::vector<std::shared_ptr<SampleTime>>{block->GetSampleTime()};
            const int inputIndex = isMultirate ? block->GetSampleTime()->GetInputMultirateSampleTimeIndex() : 0;
            const int outputIndex = isMultirate ? block->GetSampleTime()->GetOutputMultirateSampleTimeIndex() : 0;
            for (int i = 0; i < static_cast<int>(blockSampleTimes.size()); i++)
            {
                std::shared_ptr<SampleTime> sampleTime;
                if (blockSampleTimes[i]->GetSampleTimeType() == SampleTimeType::discrete)
                {
                    sampleTime = findSampleTime(blocksForEachDiscreteSampleTime, blockSampleTimes[i]);
                }
                else if (blockSampleTimes[i]->GetSampleTimeType() == SampleTimeType::continuous)
                {
                    sampleTime = findSampleTime(blocksForEachContinuousSampleTimeGroup, blockSampleTimes[i]);
                }
                else
                {
                    continue;
                }
                blockToProcess.sampleTimes.push_back(sampleTime);
                if (i == inputIndex)
                {
                    blockToProcess.inputSampleTime = sampleTime;
                }
                if (i == outputIndex)
                {
                    blockToProcess.outputSampleTime = sampleTime;
                }
            }
            (block->IsBlockFreeSource() ? this->freeSourcesToProcess : this->otherBlocksToProcess).push_back(blockToProcess);
        }
    }

    void SimulationManager::InitializeDiscreteTimeHits()
    {
        const double startTime = this->simulationOptions->startTime;
        for (const auto& [sampleTime, blocks] : this->blocksForEachDiscreteSampleTime)
        {
            const double samplePeriod = sampleTime->GetDiscreteSampleTime();
            const double samples = (this->simulationOptions->stopTime - startTime) / samplePeriod;
            // With some tolerance, to not lose the sample of the stop time by rounding
            const std::int64_t lastSample = static_cast<std::int64_t>(std::floor(samples + 1e-9 * std::max(1.0, std::min(samples, 1e5))));
            this->discreteTimeHits[sampleTime] = {samplePeriod, lastSample, 0, startTime};
        }

        for (const auto& [sampleTime, odeSolver] : this->odeSolversForEachContinuousSampleTimeGroup)
        {
            odeSolver->AlignKnownTimeHits([this](double time) { return this->AlignToDiscreteTimeHits(time); });
        }
    }

    double SimulationManager::GetTimeHitOfSample(const DiscreteTimeHits& timeHits, std::int64_t sample) const
    {
        return std::min(this->simulationOptions->startTime + sample * timeHits.samplePeriod, this->simulationOptions->stopTime);
    }

    void SimulationManager::SetNextSample(DiscreteTimeHits& timeHits, std::int64_t sample) const
    {
        timeHits.nextSample = sample;
        timeHits.nextTimeHit = sample <= timeHits.lastSample ? this->AlignToDiscreteTimeHits(this->GetTimeHitOfSample(timeHits, sample))
                                                             : std::numeric_limits<double>::infinity();
    }

    double SimulationManager::AlignToDiscreteTimeHits(double time) const
    {
        if (AreTimesEqual(time, this->simulationOptions->stopTime))
        {
            return this->simulationOptions->stopTime; // Exactly, to not have another time hit just after it
        }

        double alignedTime = std::numeric_limits<double>::infinity();
        for (const auto& [sampleTime, timeHits] : this->discreteTimeHits)
        {
            const double nearestSample = std::round((time - this->simulationOptions->startTime) / timeHits.samplePeriod);
            if (nearestSample >= 0 && nearestSample <= timeHits.lastSample)
            {
                const double timeHit = this->GetTimeHitOfSample(timeHits, static_cast<std::int64_t>(nearestSample));
                if (AreTimesEqual(timeHit, time))
                {
                    alignedTime = std::min(alignedTime, timeHit);
                }
            }
        }
        return std::isfinite(alignedTime) ? alignedTime : time;
    }

    void SimulationManager::FindConnectedDiscreteSampleTimes()
    {
        auto isMixed = [](const std::shared_ptr<SampleTime>& continuous, const std::shared_ptr<SampleTime>& discrete) {
            return continuous && discrete && continuous->GetSampleTimeType() == SampleTimeType::continuous && discrete->GetSampleTimeType() == SampleTimeType::discrete;
        };

        std::unordered_map<const ISimulationBlock*, const BlockToProcess*> blocksToProcess;
        for (const auto* blocks : {&this->freeSourcesToProcess, &this->otherBlocksToProcess})
        {
            for (const auto& blockToProcess : *blocks)
            {
                blocksToProcess[blockToProcess.block.get()] = &blockToProcess;

                // The blocks with both kinds of sample time are the ones that convert between them
                for (const auto& continuous : blockToProcess.sampleTimes)
                {
                    for (const auto& discrete : blockToProcess.sampleTimes)
                    {
                        if (isMixed(continuous, discrete))
                        {
                            this->connectedDiscreteSampleTimes[continuous].insert(discrete);
                        }
                    }
                }
            }
        }

        for (const auto& link : this->simulationModel->portLinks)
        {
            const auto& originSampleTime = blocksToProcess.at(link->originBlock.get())->outputSampleTime;
            const auto& sinkSampleTime = blocksToProcess.at(link->sinkBlock.get())->inputSampleTime;
            this->CheckSolversOfLink(*link, originSampleTime, sinkSampleTime);
            const bool isOriginContinuous = isMixed(originSampleTime, sinkSampleTime);
            if (!isOriginContinuous && !isMixed(sinkSampleTime, originSampleTime))
            {
                continue;
            }

            const auto& continuous = isOriginContinuous ? originSampleTime : sinkSampleTime;
            const auto& discrete = isOriginContinuous ? sinkSampleTime : originSampleTime;
            this->ReportMixedRateLink(*link, isOriginContinuous, discrete->GetDiscreteSampleTime());
            if (this->simulationOptions->automaticRateTransitions)
            {
                this->connectedDiscreteSampleTimes[continuous].insert(discrete);
            }
        }
    }

    void SimulationManager::CheckSolversOfLink(const PortLink& link, const std::shared_ptr<SampleTime>& originSampleTime, const std::shared_ptr<SampleTime>& sinkSampleTime) const
    {
        if (!originSampleTime || !sinkSampleTime || originSampleTime->GetSampleTimeType() != SampleTimeType::continuous || sinkSampleTime->GetSampleTimeType() != SampleTimeType::continuous
            || originSampleTime->GetContinuousSampleTimeGroup() == sinkSampleTime->GetContinuousSampleTimeGroup())
        {
            return;
        }
        // Each solver takes its own steps, so between them it would use values of the other one that are old, or from the
        // middle of a step
        throw std::invalid_argument("Block " + link.originBlock->GetDescription() + ", that is in the ContinuousSampleTimeGroup " + std::to_string(originSampleTime->GetContinuousSampleTimeGroup())
            + ", is connected directly to block " + link.sinkBlock->GetDescription() + ", that is in the " + std::to_string(sinkSampleTime->GetContinuousSampleTimeGroup())
            + ". Each group has its own solver, and their steps are not synchronized. " + SOLUTION_FOR_DIFFERENT_SOLVERS);
    }

    double SimulationManager::GetNextConnectedDiscreteTimeHit(const std::shared_ptr<SampleTime>& continuousSampleTime) const
    {
        double nextTimeHit = std::numeric_limits<double>::infinity();
        const auto discreteSampleTimes = this->connectedDiscreteSampleTimes.find(continuousSampleTime);
        if (discreteSampleTimes != this->connectedDiscreteSampleTimes.end())
        {
            for (const auto& discrete : discreteSampleTimes->second)
            {
                nextTimeHit = std::min(nextTimeHit, this->discreteTimeHits.at(discrete).nextTimeHit);
            }
        }
        return nextTimeHit;
    }

    void SimulationManager::ReportMixedRateLink(const PortLink& link, bool isOriginContinuous, double samplePeriod) const
    {
        std::ostringstream discreteDescription;
        discreteDescription << "discrete, " << samplePeriod << " s";
        const std::string description =
            "Block " + link.originBlock->GetDescription() + ", that is " + (isOriginContinuous ? "continuous" : discreteDescription.str()) +
            ", is connected directly to block " + link.sinkBlock->GetDescription() + ", that is " + (isOriginContinuous ? discreteDescription.str() : "continuous") + ".";
        const std::string solution = std::string("Add a ") + (isOriginContinuous ? "ContinuousToDiscrete" : "DiscreteToContinuous") + " block between them";

        if (this->simulationOptions->automaticRateTransitions)
        {
            PSL_LOG_WARN("engine/sample-times", "{} The signal is {}. {} to make it explicit.",
                description, isOriginContinuous ? "sampled at each time hit of the discrete block" : "held between samples", solution);
        }
        else if (this->simulationOptions->failOnMixedRateTransition)
        {
            throw std::invalid_argument(description + " " + solution + ", or set AutomaticRateTransitions to true.");
        }
        else
        {
            PSL_LOG_WARN("engine/sample-times", "{} The solver does not stop at the samples, so the result depends on the steps that it takes. {}, or set AutomaticRateTransitions to true.",
                description, solution);
        }
    }

    double SimulationManager::RunSimulationStep()
    {
        if (this->hasRunFullSimulation)
        {
            PSL_LOG_ERROR("engine/loop", "Simulation manager has already ran full simulation, cannot run step by step.");
            return -1;
        }   

        this->isRunningStepByStep = true;
        
        if (!this->isFirstStepDone)
        {
            this->isFirstStepDone = true;
            this->StartSimulation();
        }

        this->ProcessTimeHit(this->currentTime, this->nextSampleTimesToProcess);
        if (!this->AdvanceToNextTimeHit())
        {
            this->currentTime = this->simulationOptions->stopTime;
            this->nextSampleTimesToProcess = {};
        }
        return this->currentTime;
    }

    std::shared_ptr<SimulationOutput> SimulationManager::GetSimulationOutput()
    {
        return this->simulationOutput;
    }

    std::shared_ptr<SimulationOutput> SimulationManager::RunSimulation()
    {  
        if (this->isRunningStepByStep)
        {
            PSL_LOG_ERROR("engine/loop", "Simulation manager is already running step by step, can not run full simulation.");
            return this->simulationOutput;
        }   

        this->hasRunFullSimulation = true;

        auto simulationStartTime = std::chrono::system_clock::now();
        
        this->StartSimulation();

        PSL_LOG_DEBUG("engine/loop", "Main simulation loop start");
        do
        {
            PSL_LOG_DEBUG("engine/loop", "Current time: {}", currentTime);

            if (simulationOptions->runInNaturalTime)
            {
                auto targetTime = simulationStartTime + std::chrono::duration<double>((currentTime - simulationOptions->startTime)/simulationOptions->naturalTimeSpeedMultiplier);

                std::this_thread::sleep_until(targetTime);
                auto actualTime = std::chrono::system_clock::now();
                auto elapsedRealTime = std::chrono::duration<double>(actualTime - simulationStartTime).count();
                PSL_LOG_DEBUG("engine/loop", "Simulated Time: {}, Real Time Elapsed: {} seconds", currentTime, elapsedRealTime);            
            }

            this->ProcessTimeHit(currentTime, this->nextSampleTimesToProcess);
        } while (this->AdvanceToNextTimeHit());
        PSL_LOG_DEBUG("engine/loop", "Simulation end");

        return this->simulationOutput;
    }

    void SimulationManager::StartSimulation()
    {
        this->currentTime = simulationOptions->startTime;
        PSL_LOG_DEBUG("engine/loop", "Simulation start");

        for (auto& block : blocksWithConstantSampleTime)
        {
            this->ProcessBlock(simulationModel, block, block->GetSampleTime(), currentTime);
        }

        // All the other blocks have a time hit at the start
        this->nextSampleTimesToProcess = {};
        for (const auto& [sampleTime, odeSolver] : this->odeSolversForEachContinuousSampleTimeGroup)
        {
            this->nextSampleTimesToProcess.push_back(sampleTime);
        }
        for (auto& [sampleTime, timeHits] : this->discreteTimeHits)
        {
            if (timeHits.lastSample >= 0)
            {
                this->nextSampleTimesToProcess.push_back(sampleTime);
            }
            this->SetNextSample(timeHits, 1);
        }
    }

    void SimulationManager::ProcessTimeHit(double currentTime, const std::vector<std::shared_ptr<SampleTime>>& sampleTimesToProcess)
    {
        for (const auto& block : this->simulationBlocksForceOutputUpdate)
        {
            this->ProcessBlock(simulationModel, block, block->GetSampleTime(), currentTime, true);
        }
        this->simulationBlocksForceOutputUpdate.clear();

        for (const auto& sampleTime : sampleTimesToProcess)
        {
            if (sampleTime->GetSampleTimeType() == SampleTimeType::continuous)
            {
                this->odeSolversForEachContinuousSampleTimeGroup[sampleTime]->UpdateStatesToNextTimeHits();
            }
        }

        this->ProcessBlocksInSampleTimes(sampleTimesToProcess);

        if (this->isStopRequested || currentTime >= this->simulationOptions->stopTime)
        {
            return;
        }

        // With the outputs of all the blocks known, solve the step that starts now
        for (const auto& sampleTime : sampleTimesToProcess)
        {
            if (sampleTime->GetSampleTimeType() == SampleTimeType::continuous)
            {
                auto odeSolver = this->odeSolversForEachContinuousSampleTimeGroup[sampleTime];
                const double suggestedTimeStep = odeSolver->GetNextSuggestedTimeStep();
                odeSolver->DoStep(currentTime, std::isnan(suggestedTimeStep) ? odeSolver->firstTimeStep : suggestedTimeStep,
                    this->GetNextConnectedDiscreteTimeHit(sampleTime));
            }
        }
    }

    const SimulationManager::TimeHitBlocks& SimulationManager::GetBlocksInSampleTimes(const std::vector<std::shared_ptr<SampleTime>>& sampleTimes)
    {
        const auto [iterator, isNewCombination] = this->blocksForEachSampleTimeCombination.try_emplace(sampleTimes);
        TimeHitBlocks& timeHitBlocks = iterator->second;
        if (!isNewCombination)
        {
            return timeHitBlocks;
        }

        auto addBlocksWithTimeHit = [&sampleTimes](const std::vector<BlockToProcess>& allBlocks, std::vector<BlockToProcess>& blocksWithTimeHit) {
            for (BlockToProcess blockToProcess : allBlocks)
            {
                auto& blockSampleTimes = blockToProcess.sampleTimes;
                blockSampleTimes.erase(std::remove_if(blockSampleTimes.begin(), blockSampleTimes.end(), [&sampleTimes](const auto& sampleTime) {
                    return std::find(sampleTimes.begin(), sampleTimes.end(), sampleTime) == sampleTimes.end();
                }), blockSampleTimes.end());
                if (!blockSampleTimes.empty())
                {
                    blocksWithTimeHit.push_back(blockToProcess);
                }
            }
        };
        addBlocksWithTimeHit(this->freeSourcesToProcess, timeHitBlocks.freeSources);
        addBlocksWithTimeHit(this->otherBlocksToProcess, timeHitBlocks.otherBlocks);
        return timeHitBlocks;
    }

    void SimulationManager::ProcessBlocksInSampleTimes(const std::vector<std::shared_ptr<SampleTime>>& sampleTimes)
    {
        const TimeHitBlocks& timeHitBlocks = this->GetBlocksInSampleTimes(sampleTimes);
        auto computeOutputs = [this](const BlockToProcess& blockToProcess) {
            for (const auto& sampleTime : blockToProcess.sampleTimes)
            {
                blockToProcess.block->ComputeOutputsOfBlock(sampleTime, this->currentTime, false);
            }
        };

        // Safety net for the blocks that declare their inputs without direct feedthrough, but still read them when
        // computing their outputs instead of in UpdateStates. The outputs of the free sources are copied once all of
        // them are computed, so the result of those blocks does not depend on the order (although it is one sample late).
        // The blocks that follow the declaration do not need this.
        // TODO: Reevaluate if this is needed once the blocks of all the plugins (FMU, shared library...) use UpdateStates.
        for (const auto& freeSource : timeHitBlocks.freeSources)
        {
            computeOutputs(freeSource);
        }
        for (const auto& freeSource : timeHitBlocks.freeSources)
        {
            this->simulationModel->PropagateOutputs(freeSource.block);
        }

        for (const auto& otherBlock : timeHitBlocks.otherBlocks)
        {
            computeOutputs(otherBlock);
            this->simulationModel->PropagateOutputs(otherBlock.block);
        }

        for (const auto* blocksToProcess : {&timeHitBlocks.freeSources, &timeHitBlocks.otherBlocks})
        {
            for (const auto& blockToProcess : *blocksToProcess)
            {
                for (const auto& sampleTime : blockToProcess.sampleTimes)
                {
                    blockToProcess.block->NotifyReadInputs(sampleTime, this->currentTime);
                    blockToProcess.block->RunOperation(this->currentTime, [&] { blockToProcess.block->UpdateStates(sampleTime, this->currentTime); });
                }
            }
        }
    }

    bool SimulationManager::AdvanceToNextTimeHit()
    {
        if (this->isStopRequested || this->currentTime >= this->simulationOptions->stopTime)
        {
            return false;
        }

        double nextTimeHit = std::numeric_limits<double>::infinity();
        std::vector<std::shared_ptr<SampleTime>> sampleTimes = {};
        auto addTimeHit = [&nextTimeHit, &sampleTimes](const std::shared_ptr<SampleTime>& sampleTime, double timeHit) {
            if (timeHit < nextTimeHit)
            {
                nextTimeHit = timeHit;
                sampleTimes = {sampleTime};
            }
            else if (timeHit == nextTimeHit && !sampleTimes.empty())
            {
                sampleTimes.push_back(sampleTime);
            }
        };

        for (const auto& [sampleTime, timeHits] : this->discreteTimeHits)
        {
            addTimeHit(sampleTime, timeHits.nextTimeHit);
        }
        for (const auto& [sampleTime, odeSolver] : this->odeSolversForEachContinuousSampleTimeGroup)
        {
            addTimeHit(sampleTime, std::min(odeSolver->GetNextTimeHit(), this->simulationOptions->stopTime));
        }

        if (sampleTimes.empty())
        {
            return false;
        }
        for (auto& [sampleTime, timeHits] : this->discreteTimeHits)
        {
            if (timeHits.nextTimeHit == nextTimeHit)
            {
                this->SetNextSample(timeHits, timeHits.nextSample + 1);
            }
        }
        this->currentTime = nextTimeHit;
        this->nextSampleTimesToProcess = sampleTimes;
        return true;
    }

    void SimulationManager::ProcessBlock(std::shared_ptr<SimulationModel> simulationModel, std::shared_ptr<ISimulationBlock> block, std::shared_ptr<SampleTime> sampleTime, double currentTime, bool isMinorStep)
    {
        PSL_LOG_DEBUG("engine/loop", "Processing block: {} at time {}", block->GetId(), currentTime);
        block->ComputeOutputsOfBlock(sampleTime, currentTime, isMinorStep);
        simulationModel->PropagateOutputs(block);
    }
}