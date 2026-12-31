#include "SimulationModel.h"
#include <stdexcept>
#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <sstream>
#include "Logging.h"

namespace PySysLinkBase
{  
    namespace
    {
        // The longest period with time hits at all the samples of both periods. One of them is returned as it is when it
        // is the result, so that inheriting a period does not change its rounding.
        double GetCommonDivisor(double period1, double period2)
        {
            const double shortest = std::min(period1, period2);
            double divisor = std::max(period1, period2);
            double remainder = shortest;
            while (remainder > 1e-9 * shortest)
            {
                const double nextRemainder = std::abs(std::remainder(divisor, remainder));
                divisor = remainder;
                remainder = nextRemainder;
            }

            const double parts = std::round(shortest / divisor);
            if (parts > 1e6)
            {
                std::ostringstream message;
                message << "Discrete sample times are incompatible: " << period1 << " and " << period2 << " have no common divisor.";
                throw std::runtime_error(message.str());
            }
            return shortest / parts;
        }
    }

    SimulationModel::SimulationModel(std::vector<std::shared_ptr<ISimulationBlock>> simulationBlocks, std::vector<std::shared_ptr<PortLink>> portLinks, std::shared_ptr<IBlockEventsHandler> blockEventsHandler) 
    {
        this->simulationBlocks.insert(this->simulationBlocks.end(), std::make_move_iterator(simulationBlocks.begin()), std::make_move_iterator(simulationBlocks.end()));
        this->portLinks.insert(this->portLinks.end(), std::make_move_iterator(portLinks.begin()), std::make_move_iterator(portLinks.end()));
        this->blockEventsHandler = blockEventsHandler;
    }

    const std::vector<std::shared_ptr<InputPort>> SimulationModel::GetConnectedPorts(const std::shared_ptr<ISimulationBlock> originBlock, int outputPortIndex) const
    {
        std::vector<std::shared_ptr<InputPort>> connectedPorts = {};
        for (int i=0; i < this->portLinks.size(); i++)
        {
            if (this->portLinks[i]->originBlock == originBlock && this->portLinks[i]->originBlockPortIndex == outputPortIndex)
            {
                connectedPorts.push_back(this->portLinks[i]->sinkBlock->GetInputPorts()[this->portLinks[i]->sinkBlockPortIndex]);
            }
        }
        return connectedPorts;
    }
    
    const std::pair<std::vector<std::shared_ptr<ISimulationBlock>>, std::vector<int>> SimulationModel::GetConnectedBlocks(const std::shared_ptr<ISimulationBlock> originBlock, int outputPortIndex) const
    {
        std::vector<std::shared_ptr<ISimulationBlock>> connectedBlocks = {};
        std::vector<int> connectedPortIndexes = {};
        for (int i=0; i < this->portLinks.size(); i++)
        {
            if (this->portLinks[i]->originBlock == originBlock && this->portLinks[i]->originBlockPortIndex == outputPortIndex)
            {
                connectedBlocks.push_back(this->portLinks[i]->sinkBlock);
                connectedPortIndexes.push_back(this->portLinks[i]->sinkBlockPortIndex);
            }
        }
        return std::pair<std::vector<std::shared_ptr<ISimulationBlock>>, std::vector<int>>(connectedBlocks, connectedPortIndexes);
    }

    void SimulationModel::CheckLinks() const
    {
        std::unordered_map<const ISimulationBlock*, std::vector<int>> linksOfInputs;
        for (const auto& block : this->simulationBlocks)
        {
            linksOfInputs[block.get()].resize(block->GetInputPorts().size(), 0);
        }

        for (const auto& link : this->portLinks)
        {
            if (link->originBlockPortIndex < 0 || link->originBlockPortIndex >= link->originBlock->GetOutputPorts().size())
            {
                throw std::out_of_range("Block " + link->originBlock->GetDescription() + " has no output port " + std::to_string(link->originBlockPortIndex) + ".");
            }
            auto& linksOfBlock = linksOfInputs.at(link->sinkBlock.get());
            if (link->sinkBlockPortIndex < 0 || link->sinkBlockPortIndex >= linksOfBlock.size())
            {
                throw std::out_of_range("Block " + link->sinkBlock->GetDescription() + " has no input port " + std::to_string(link->sinkBlockPortIndex) + ".");
            }
            linksOfBlock[link->sinkBlockPortIndex] += 1;
        }

        for (const auto& block : this->simulationBlocks)
        {
            const auto& linksOfBlock = linksOfInputs.at(block.get());
            for (std::size_t i = 0; i < linksOfBlock.size(); i++)
            {
                if (linksOfBlock[i] > 1)
                {
                    throw std::runtime_error("Block " + block->GetDescription() + " has more than one link to the input port " + std::to_string(i) + ".");
                }
                if (linksOfBlock[i] == 0)
                {
                    PSL_LOG_WARN("engine/parsing", "Block {} has nothing connected to the input port {}.", block->GetDescription(), i);
                }
            }
        }
    }

    void SimulationModel::PropagateOutputs(const std::shared_ptr<ISimulationBlock>& block)
    {
        auto it = this->connectedPorts.find(block.get());
        if (it == this->connectedPorts.end())
        {
            std::vector<std::vector<std::shared_ptr<InputPort>>> portsOfBlock;
            for (std::size_t i = 0; i < block->GetOutputPorts().size(); i++)
            {
                portsOfBlock.push_back(this->GetConnectedPorts(block, i));
            }
            it = this->connectedPorts.emplace(block.get(), std::move(portsOfBlock)).first;
        }

        const auto outputPorts = block->GetOutputPorts();
        for (std::size_t i = 0; i < it->second.size(); i++)
        {
            for (const auto& connectedPort : it->second[i])
            {
                outputPorts[i]->TryCopyValueToPort(*connectedPort);
            }
        }
    }

    const std::vector<std::shared_ptr<ISimulationBlock>> SimulationModel::GetOrderedBlocks() const
    {
        const std::size_t blockNumber = this->simulationBlocks.size();
        std::unordered_map<const ISimulationBlock*, std::size_t> indexes;
        for (std::size_t i = 0; i < blockNumber; i++)
        {
            indexes[this->simulationBlocks[i].get()] = i;
        }

        std::vector<std::vector<std::size_t>> origins(blockNumber);
        std::vector<std::vector<std::size_t>> sinks(blockNumber);
        for (const auto& link : this->portLinks)
        {
            const auto sinkPorts = link->sinkBlock->GetInputPorts();
            if (link->sinkBlockPortIndex < 0 || link->sinkBlockPortIndex >= sinkPorts.size())
            {
                throw std::out_of_range("Block " + link->sinkBlock->GetDescription() + " has no input port " + std::to_string(link->sinkBlockPortIndex) + ".");
            }

            // Blocks without outputs only read their inputs, so they need the current ones
            if (link->sinkBlock->GetOutputPorts().empty() || sinkPorts[link->sinkBlockPortIndex]->HasDirectFeedthrough())
            {
                const std::size_t origin = indexes.at(link->originBlock.get());
                const std::size_t sink = indexes.at(link->sinkBlock.get());
                origins[sink].push_back(origin);
                sinks[origin].push_back(sink);
            }
        }

        std::vector<std::size_t> pendingOrigins(blockNumber);
        using Candidate = std::pair<bool, std::size_t>; // Free sources go first, then the order of the model
        std::priority_queue<Candidate, std::vector<Candidate>, std::greater<Candidate>> readyBlocks;
        auto addReadyBlock = [&](std::size_t i) {
            readyBlocks.push({!this->simulationBlocks[i]->IsBlockFreeSource(), i});
        };
        for (std::size_t i = 0; i < blockNumber; i++)
        {
            pendingOrigins[i] = origins[i].size();
            if (pendingOrigins[i] == 0)
            {
                addReadyBlock(i);
            }
        }

        std::vector<std::shared_ptr<ISimulationBlock>> orderedBlocks;
        std::vector<bool> isOrdered(blockNumber, false);
        while (!readyBlocks.empty())
        {
            const std::size_t i = readyBlocks.top().second;
            readyBlocks.pop();
            orderedBlocks.push_back(this->simulationBlocks[i]);
            isOrdered[i] = true;
            for (const std::size_t sink : sinks[i])
            {
                if (--pendingOrigins[sink] == 0)
                {
                    addReadyBlock(sink);
                }
            }
        }

        if (orderedBlocks.size() != blockNumber)
        {
            throw std::runtime_error(this->DescribeAlgebraicLoop(origins, isOrdered));
        }
        return orderedBlocks;
    }

    std::string SimulationModel::DescribeAlgebraicLoop(const std::vector<std::vector<std::size_t>>& origins, const std::vector<bool>& isOrdered) const
    {
        // Every block that could not be ordered has at least one origin that could not either, so going back from any
        // of them ends in a loop
        std::size_t current = std::find(isOrdered.begin(), isOrdered.end(), false) - isOrdered.begin();
        std::vector<std::size_t> path;
        auto loopStart = path.end();
        while ((loopStart = std::find(path.begin(), path.end(), current)) == path.end())
        {
            path.push_back(current);
            current = *std::find_if(origins[current].begin(), origins[current].end(), [&](std::size_t origin) { return !isOrdered[origin]; });
        }

        std::vector<std::size_t> loop(loopStart, path.end());
        std::reverse(loop.begin(), loop.end());
        loop.push_back(loop.front());

        std::string description;
        for (const std::size_t i : loop)
        {
            const auto& block = this->simulationBlocks[i];
            description += (description.empty() ? "" : " -> ") + block->GetDescription();
        }
        return "Algebraic loop found: " + description + ". The output of each of these blocks depends directly on the previous one. "
               "Add a block that breaks the loop, such as a delay or an integrator.";
    }

    const std::shared_ptr<ISimulationBlock> SimulationModel::GetOriginBlock(const std::shared_ptr<ISimulationBlock> sinkBlock, int sinkBlockPortIndex) const 
    {
        for (const auto& link : portLinks) {
            if (link->sinkBlock == sinkBlock && link->sinkBlockPortIndex == sinkBlockPortIndex) {
                return link->originBlock;
            }
        }
        return nullptr; // No connection found
    }

    void SimulationModel::PropagateSampleTimes() {
        // Helper lambdas
        auto hasKnownInputSampleTime = [](const std::shared_ptr<SampleTime> sampleTime) -> bool {
            if (sampleTime->GetSampleTimeType() != SampleTimeType::multirate)
            {
                return sampleTime->GetSampleTimeType() != SampleTimeType::inherited;
            }
            else
            {
                if (sampleTime->HasMultirateInheritedSampleTime())
                {
                    if (sampleTime->GetInputMultirateSampleTimeIndex() == -1)
                    {
                        return false;
                    }
                    else
                    {
                        if (sampleTime->IsInputMultirateInherited())
                        {
                            return false;
                        }
                        else
                        {
                            return true;
                        }
                    }
                }
                else
                {
                    if (sampleTime->GetInputMultirateSampleTimeIndex() == -1)
                    {
                        return false;
                    }
                    else
                    {
                        return true;
                    }
                }
            }
        };
        auto hasKnownOutputSampleTime = [](const std::shared_ptr<SampleTime> sampleTime) -> bool {
            if (sampleTime->GetSampleTimeType() != SampleTimeType::multirate)
            {
                return sampleTime->GetSampleTimeType() != SampleTimeType::inherited;
            }
            else
            {
                PSL_LOG_DEBUG("engine/sample-times", "Multirate sample time found, output index: {}", sampleTime->GetOutputMultirateSampleTimeIndex());
                if (sampleTime->HasMultirateInheritedSampleTime())
                {
                    if (sampleTime->GetOutputMultirateSampleTimeIndex() == -1)
                    {
                        return false;
                    }
                    else
                    {
                        if (sampleTime->IsOutputMultirateInherited())
                        {
                            return false;
                        }
                        else
                        {
                            return true;
                        }
                    }
                }
                else
                {
                    if (sampleTime->GetOutputMultirateSampleTimeIndex() == -1)
                    {
                        return false;
                    }
                    else
                    {
                        return true;
                    }
                }
            }
        };

        auto hasKnownSampleTime = [](const std::shared_ptr<SampleTime> sampleTime) -> bool {
            if (sampleTime->GetSampleTimeType() != SampleTimeType::multirate)
            {
                return sampleTime->GetSampleTimeType() != SampleTimeType::inherited;
            }
            else
            {
                if (sampleTime->HasMultirateInheritedSampleTime())
                {
                    return false;
                }
                else
                {
                    return true;
                }
            }
        };

        auto resolveSampleTime = [](const std::shared_ptr<SampleTime> st1, const std::shared_ptr<SampleTime> st2) -> std::shared_ptr<SampleTime> {
            if (st1->GetSampleTimeType() == SampleTimeType::multirate || st2->GetSampleTimeType() == SampleTimeType::multirate) {
                throw std::runtime_error("Multirate sample times are not supported for sample time resolution.");
            }
            if (st1->GetSampleTimeType() == SampleTimeType::constant && st2->GetSampleTimeType() == SampleTimeType::constant) {
                return st1; // Constants resolve to constant
            }
            if (st1->GetSampleTimeType() == SampleTimeType::continuous && st2->GetSampleTimeType() == SampleTimeType::continuous) {
                return st1; // Continuous resolves to continuous. The blocks that inherit it have only one group.
            }
            if (st1->GetSampleTimeType() == SampleTimeType::discrete && st2->GetSampleTimeType() == SampleTimeType::discrete) {
                return std::make_shared<SampleTime>(SampleTimeType::discrete, GetCommonDivisor(st1->GetDiscreteSampleTime(), st2->GetDiscreteSampleTime()));
            }
            if (st1->GetSampleTimeType() == SampleTimeType::constant) return st2;
            if (st2->GetSampleTimeType() == SampleTimeType::constant) return st1;

            // Mixed continuous and discrete resolve to continuous, as it is the fastest one. The SimulationManager
            // converts between rates, or reports it, on each of the links that mix them.
            return st1->GetSampleTimeType() == SampleTimeType::continuous ? st1 : st2;
        };

        auto getSampleTimeInIndex = [](const std::shared_ptr<SampleTime>& sampleTime, int multirateIndex) -> std::shared_ptr<SampleTime> {
            return sampleTime->GetSampleTimeType() == SampleTimeType::multirate && multirateIndex != -1 ? sampleTime->GetMultirateSampleTimes()[multirateIndex] : sampleTime;
        };

        // A block can only inherit one of the groups of the blocks connected to its inputs, or to its outputs
        auto checkInheritedGroup = [&](const std::shared_ptr<ISimulationBlock>& block, bool isInput) {
            std::shared_ptr<ISimulationBlock> firstBlock;
            int firstGroup = -1;
            for (const auto& link : this->portLinks)
            {
                if ((isInput ? link->sinkBlock : link->originBlock) != block)
                {
                    continue;
                }
                const auto& connectedBlock = isInput ? link->originBlock : link->sinkBlock;
                auto sampleTime = connectedBlock->GetSampleTime();
                if (sampleTime->GetSampleTimeType() == SampleTimeType::multirate)
                {
                    sampleTime = getSampleTimeInIndex(sampleTime, isInput ? sampleTime->GetOutputMultirateSampleTimeIndex() : sampleTime->GetInputMultirateSampleTimeIndex());
                }
                if (sampleTime->GetSampleTimeType() != SampleTimeType::continuous)
                {
                    continue;
                }
                const int group = sampleTime->GetContinuousSampleTimeGroup();
                if (!firstBlock)
                {
                    firstBlock = connectedBlock;
                    firstGroup = group;
                }
                else if (group != firstGroup)
                {
                    throw std::invalid_argument("Block " + block->GetDescription() + " inherits its solver from the blocks connected to it, but they have different ones: "
                        + firstBlock->GetDescription() + " is in the ContinuousSampleTimeGroup " + std::to_string(firstGroup) + ", and "
                        + connectedBlock->GetDescription() + " in the " + std::to_string(group) + ". " + SOLUTION_FOR_DIFFERENT_SOLVERS);
                }
            }
        };

        // inheritingSampleTime is the one that would be replaced by the result. If it is not inherited there is
        // nothing to replace, and the SimulationManager checks the links between different sample times.
        auto resolveSampleTimes = [&](std::vector<std::shared_ptr<SampleTime>> sampleTimes, const std::shared_ptr<SampleTime>& inheritingSampleTime,
                                      const std::shared_ptr<ISimulationBlock>& block, bool isInput) -> std::shared_ptr<SampleTime> {
            if (inheritingSampleTime->GetSampleTimeType() == SampleTimeType::inherited)
            {
                const auto supportedTypes = inheritingSampleTime->GetSupportedSampleTimeTypesForInheritance();
                const bool isContinuousSupported = std::find(supportedTypes.begin(), supportedTypes.end(), SampleTimeType::continuous) != supportedTypes.end();
                const bool hasDiscrete = std::any_of(sampleTimes.begin(), sampleTimes.end(), [](const auto& sampleTime) {
                    return sampleTime->GetSampleTimeType() == SampleTimeType::discrete;
                });
                if (!isContinuousSupported && hasDiscrete)
                {
                    sampleTimes.erase(std::remove_if(sampleTimes.begin(), sampleTimes.end(), [](const auto& sampleTime) {
                        return sampleTime->GetSampleTimeType() == SampleTimeType::continuous;
                    }), sampleTimes.end());
                }
                else if (isContinuousSupported)
                {
                    checkInheritedGroup(block, isInput);
                }
            }

            std::shared_ptr<SampleTime> resolvedSampleTime = sampleTimes.front();
            for (const auto& sampleTime : sampleTimes)
            {
                resolvedSampleTime = resolveSampleTime(resolvedSampleTime, sampleTime);
            }
            return resolvedSampleTime;
        };

        auto describeInheritanceError = [](const ISimulationBlock& block, const SampleTime& resolvedSampleTime, const std::vector<SampleTimeType>& supportedTypes) -> std::string {
            std::string supported;
            for (const auto type : supportedTypes)
            {
                supported += (supported.empty() ? "" : ", ") + SampleTime::SampleTimeTypeString(type);
            }
            return "Sample time propagation failed: Block " + block.GetDescription() + " inherits its sample time, and the blocks connected to it are "
                + SampleTime::SampleTimeTypeString(resolvedSampleTime.GetSampleTimeType()) + ", but it only supports: " + supported
                + ". Set the sample time of the block instead of inheriting it, or convert the signal before it.";
        };

        bool performForwardPropagation = true;
        while (performForwardPropagation) {
            performForwardPropagation = false;
            bool sampleTimeProgressMade = false;
            PSL_LOG_DEBUG("engine/sample-times", "Forward sample time propagation start");
            // Forward propagation
            bool progressMade = true;
            while (progressMade) {
                progressMade = false;

                for (const auto& block : simulationBlocks) {
                    bool allInputsResolved = true;
                    std::vector<std::shared_ptr<SampleTime>> inputSampleTimes;

                    PSL_LOG_DEBUG("engine/sample-times", "Start working with block: {}", block->GetId());

                    for (int i = 0; i < block->GetInputPorts().size(); i++) 
                    {
                        const auto originBlock = GetOriginBlock(block, i);
                        if (!originBlock) 
                        {
                            allInputsResolved = false;
                            break;
                        }

                        PSL_LOG_DEBUG("engine/sample-times", "Checking block: {}", originBlock->GetId());

                        if (!hasKnownOutputSampleTime(originBlock->GetSampleTime())) 
                        {
                            allInputsResolved = false;
                            break;
                        }
                        if (originBlock->GetSampleTime()->GetSampleTimeType() == SampleTimeType::multirate) {
                            inputSampleTimes.push_back(originBlock->GetSampleTime()->GetMultirateSampleTimes()[originBlock->GetSampleTime()->GetOutputMultirateSampleTimeIndex()]);
                        } 
                        else {
                            inputSampleTimes.push_back(originBlock->GetSampleTime());
                        }
                    }

                    if (allInputsResolved and (inputSampleTimes.size() != 0)) {
                        PSL_LOG_DEBUG("engine/sample-times", "All inputs resolved for block: {}", block->GetId());
                        const std::shared_ptr<SampleTime> blockSampleTime = block->GetSampleTime();

                        const int inputIndex = blockSampleTime->GetSampleTimeType() == SampleTimeType::multirate ? blockSampleTime->GetInputMultirateSampleTimeIndex() : -1;
                        const std::shared_ptr<SampleTime> resolvedSampleTime = resolveSampleTimes(inputSampleTimes, getSampleTimeInIndex(blockSampleTime, inputIndex), block, true);

                        if (blockSampleTime->GetSampleTimeType() == SampleTimeType::inherited) {
                            PSL_LOG_DEBUG("engine/sample-times", "Inherited sample time");

                            std::vector<SampleTimeType> supportedSampleTimeTypesForInheritance = block->GetSampleTime()->GetSupportedSampleTimeTypesForInheritance();
                            if (std::find(supportedSampleTimeTypesForInheritance.begin(), supportedSampleTimeTypesForInheritance.end(), resolvedSampleTime->GetSampleTimeType()) != supportedSampleTimeTypesForInheritance.end())
                            {
                                PSL_LOG_DEBUG("engine/sample-times", "Block {} gets sample time {}", block->GetId(), SampleTime::SampleTimeTypeString(resolvedSampleTime->GetSampleTimeType()));
                                block->SetSampleTime(resolvedSampleTime);
                                progressMade = true;
                                sampleTimeProgressMade = true;
                            }
                            else
                            {
                                throw std::runtime_error(describeInheritanceError(*block, *resolvedSampleTime, supportedSampleTimeTypesForInheritance));
                            }
                        }
                        else if (blockSampleTime->GetSampleTimeType() == SampleTimeType::multirate)
                        {
                            PSL_LOG_DEBUG("engine/sample-times", "Multirate sample time");
                            if (blockSampleTime->GetInputMultirateSampleTimeIndex() != -1)
                            {
                                if (blockSampleTime->IsInputMultirateInherited())
                                {
                                    PSL_LOG_DEBUG("engine/sample-times", "Input sample time not resolved for multirate block: {}", block->GetId());
                                    std::vector<SampleTimeType> supportedSampleTimeTypesForInheritance = block->GetSampleTime()->GetMultirateSampleTimes()[block->GetSampleTime()->GetInputMultirateSampleTimeIndex()]->GetSupportedSampleTimeTypesForInheritance();
                                    if (std::find(supportedSampleTimeTypesForInheritance.begin(), supportedSampleTimeTypesForInheritance.end(), resolvedSampleTime->GetSampleTimeType()) != supportedSampleTimeTypesForInheritance.end())
                                    {
                                        PSL_LOG_DEBUG("engine/sample-times", "Block {} gets sample time at input {}", block->GetId(), SampleTime::SampleTimeTypeString(resolvedSampleTime->GetSampleTimeType()));
                                        block->GetSampleTime()->SetMultirateSampleTimeInIndex(resolvedSampleTime, blockSampleTime->GetInputMultirateSampleTimeIndex());
                                        progressMade = true;
                                        sampleTimeProgressMade = true;
                                    }
                                    else
                                    {
                                        throw std::runtime_error(describeInheritanceError(*block, *resolvedSampleTime, supportedSampleTimeTypesForInheritance));
                                    }
                                }
                            }
                        }
                    }
                }
            }
            PSL_LOG_DEBUG("engine/sample-times", "Start backward propagation of sample time");

            // Backward propagation
            progressMade = true;
            while (progressMade) {
                progressMade = false;

                for (const auto& block : simulationBlocks) {
                    bool allOutputsResolved = true;
                    std::vector<std::shared_ptr<SampleTime>> outputSampleTimes;

                    PSL_LOG_DEBUG("engine/sample-times", "Start working with block: {}", block->GetId());
                    for (int i = 0; i < block->GetOutputPorts().size(); i++) {
                        const std::pair<std::vector<std::shared_ptr<ISimulationBlock>>, std::vector<int>> connectedBlocksInfoPair = this->GetConnectedBlocks(block, i);
                        const std::vector<std::shared_ptr<ISimulationBlock>> connectedBlocks = connectedBlocksInfoPair.first;
                        const std::vector<int> connectedPortIndexes = connectedBlocksInfoPair.second;
                        for (int j = 0; j < connectedBlocks.size(); j++) {
                            if (!connectedBlocks[j] || !hasKnownInputSampleTime(connectedBlocks[j]->GetSampleTime())) {
                                allOutputsResolved = false;
                                PSL_LOG_DEBUG("engine/sample-times", "Output not resolved for block: {}, connected block {} has unknown sample time", block->GetId(), connectedBlocks[j] ? connectedBlocks[j]->GetId() : "nullptr");
                                continue;
                            }
                            if (connectedBlocks[j]->GetSampleTime()->GetSampleTimeType() == SampleTimeType::multirate) {
                                outputSampleTimes.push_back(connectedBlocks[j]->GetSampleTime()->GetMultirateSampleTimes()[connectedBlocks[j]->GetSampleTime()->GetInputMultirateSampleTimeIndex()]);
                            }
                            else
                            {
                                outputSampleTimes.push_back(connectedBlocks[j]->GetSampleTime());
                            }
                        }
                    }

                    if (!allOutputsResolved) {
                        PSL_LOG_DEBUG("engine/sample-times", "Not all outputs resolved for block: {}, new forward propagation scheduled", block->GetId());
                        performForwardPropagation = true; // Schedule another forward propagation after this backward pass
                    }

                    if (outputSampleTimes.size() != 0) {
                        PSL_LOG_DEBUG("engine/sample-times", "Start propagating with block: {}", block->GetId());

                        const std::shared_ptr<SampleTime> blockSampleTime = block->GetSampleTime();
                        PSL_LOG_DEBUG("engine/sample-times", "Sample time type: {}", SampleTime::SampleTimeTypeString(blockSampleTime->GetSampleTimeType()));

                        const int outputIndex = blockSampleTime->GetSampleTimeType() == SampleTimeType::multirate ? blockSampleTime->GetOutputMultirateSampleTimeIndex() : -1;
                        const std::shared_ptr<SampleTime> resolvedSampleTime = resolveSampleTimes(outputSampleTimes, getSampleTimeInIndex(blockSampleTime, outputIndex), block, false);

                        if (blockSampleTime->GetSampleTimeType() == SampleTimeType::inherited) {
                            std::vector<SampleTimeType> supportedSampleTimeTypesForInheritance = block->GetSampleTime()->GetSupportedSampleTimeTypesForInheritance();
                            if (std::find(supportedSampleTimeTypesForInheritance.begin(), supportedSampleTimeTypesForInheritance.end(), resolvedSampleTime->GetSampleTimeType()) != supportedSampleTimeTypesForInheritance.end())
                            {
                                PSL_LOG_DEBUG("engine/sample-times", "Block {} gets sample time {}", block->GetId(), SampleTime::SampleTimeTypeString(resolvedSampleTime->GetSampleTimeType()));
                                block->SetSampleTime(resolvedSampleTime);
                                progressMade = true;
                                sampleTimeProgressMade = true;
                            }
                            else
                            {
                                throw std::runtime_error(describeInheritanceError(*block, *resolvedSampleTime, supportedSampleTimeTypesForInheritance));
                            }
                        }
                        else if (blockSampleTime->GetSampleTimeType() == SampleTimeType::multirate)
                        {
                            PSL_LOG_DEBUG("engine/sample-times", "Multirate sample time");
                            if (blockSampleTime->GetOutputMultirateSampleTimeIndex() != -1)
                            {
                                if (blockSampleTime->IsOutputMultirateInherited())
                                {
                                    PSL_LOG_DEBUG("engine/sample-times", "Output sample time not resolved for multirate block: {}", block->GetId());
                                    std::vector<SampleTimeType> supportedSampleTimeTypesForInheritance = block->GetSampleTime()->GetMultirateSampleTimes()[block->GetSampleTime()->GetOutputMultirateSampleTimeIndex()]->GetSupportedSampleTimeTypesForInheritance();
                                    if (std::find(supportedSampleTimeTypesForInheritance.begin(), supportedSampleTimeTypesForInheritance.end(), resolvedSampleTime->GetSampleTimeType()) != supportedSampleTimeTypesForInheritance.end())
                                    {
                                        PSL_LOG_DEBUG("engine/sample-times", "Block {} gets sample time at output {}", block->GetId(), SampleTime::SampleTimeTypeString(resolvedSampleTime->GetSampleTimeType()));
                                        block->GetSampleTime()->SetMultirateSampleTimeInIndex(resolvedSampleTime, blockSampleTime->GetOutputMultirateSampleTimeIndex());
                                        progressMade = true;
                                        sampleTimeProgressMade = true;
                                    }
                                    else
                                    {
                                        throw std::runtime_error(describeInheritanceError(*block, *resolvedSampleTime, supportedSampleTimeTypesForInheritance));
                                    }
                                }
                            }
                        }
                    }
                }
            }

            if (performForwardPropagation && !sampleTimeProgressMade) {
                throw std::runtime_error("Sample time propagation failed: unresolved sample times remain and no progress can be made.");
            }
        }
        PSL_LOG_DEBUG("engine/sample-times", "Validation start");

        // Final validation (improved diagnostics)
        auto sampleTimeDetails = [&](const std::shared_ptr<SampleTime>& st) -> std::string {
            if (!st) return "nullptr";
            std::ostringstream oss;
            oss << "type=" << SampleTime::SampleTimeTypeString(st->GetSampleTimeType());
            if (st->GetSampleTimeType() == SampleTimeType::discrete) {
                oss << " discrete=" << st->GetDiscreteSampleTime();
            } else if (st->GetSampleTimeType() == SampleTimeType::continuous) {
                oss << " group=" << st->GetContinuousSampleTimeGroup();
            } else if (st->GetSampleTimeType() == SampleTimeType::multirate) {
                oss << " multirate_size=" << st->GetMultirateSampleTimes().size()
                    << " inputIndex=" << st->GetInputMultirateSampleTimeIndex()
                    << " outputIndex=" << st->GetOutputMultirateSampleTimeIndex()
                    << " hasInherited=" << (st->HasMultirateInheritedSampleTime() ? "true" : "false");
            }
            return oss.str();
        };

        for (const auto& block : simulationBlocks) {
            if (!hasKnownSampleTime(block->GetSampleTime())) {
                // Log detailed info before throwing
                PSL_LOG_ERROR("engine/sample-times", "Sample time unresolved for block {}. Details: {}", block->GetDescription(), sampleTimeDetails(block->GetSampleTime()));
                throw std::runtime_error("Sample time propagation failed: The sample time of block " + block->GetDescription() + " cannot be inherited. Set it, or connect the block to others with a sample time.");
            }
        }

        PSL_LOG_DEBUG("engine/sample-times", "Validation complete");
    }



} // namespace PySysLinkBase
