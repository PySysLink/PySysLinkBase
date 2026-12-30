#include "ISimulationBlock.h"
#include <algorithm>

namespace PySysLinkBase
{
    ISimulationBlock::ISimulationBlock(std::map<std::string, ConfigurationValue> blockConfiguration, std::shared_ptr<IBlockEventsHandler> blockEventsHandler)
    {
        this->name = ConfigurationValueManager::TryGetConfigurationValue<std::string>("Name", blockConfiguration);
        this->id = ConfigurationValueManager::TryGetConfigurationValue<std::string>("Id", blockConfiguration);

        this->description = ISimulationBlock::Describe(blockConfiguration);

        this->inputPortNumber = ConfigurationValueManager::TryGetConfigurationValue<int>("InputPortNumber", blockConfiguration);
        this->outputPortNumber = ConfigurationValueManager::TryGetConfigurationValue<int>("OutputPortNumber", blockConfiguration);

        this->inputPortTypes = ParsePortTypeMetadatas(ConfigurationValueManager::TryGetConfigurationValue<std::vector<std::string>>("InputPortTypes", blockConfiguration));
        this->outputPortTypes = ParsePortTypeMetadatas(ConfigurationValueManager::TryGetConfigurationValue<std::vector<std::string>>("OutputPortTypes", blockConfiguration));

        this->blockEventsHandler = blockEventsHandler;

        this->calculateOutputCallbacks = {};
    }

    const std::string ISimulationBlock::GetId() const
    {
        return this->id;
    }
    const std::string ISimulationBlock::GetName() const
    {
        return this->name;
    }
    const std::string& ISimulationBlock::GetDescription() const
    {
        return this->description;
    }

    std::string ISimulationBlock::Describe(const std::map<std::string, ConfigurationValue>& blockConfiguration)
    {
        // It is used in the errors of wrong configurations, so it can not have errors
        auto getText = [&blockConfiguration](const std::string& key, const std::string& defaultText) {
            const auto it = blockConfiguration.find(key);
            const auto* text = it == blockConfiguration.end() ? nullptr : std::get_if<std::string>(&it->second);
            return text ? *text : defaultText;
        };
        return "'" + getText("Name", "") + "' (" + getText("BlockClass", getText("BlockType", "unknown class")) + ", id " + getText("Id", "unknown") + ")";
    }

    std::shared_ptr<ISimulationBlock> ISimulationBlock::FindBlockById(std::string id, const std::vector<std::shared_ptr<ISimulationBlock>>& blocksToFind)
    {
        auto it = std::find_if(blocksToFind.begin(), blocksToFind.end(), [&id](const std::shared_ptr<ISimulationBlock>& block) {return block->GetId() == id;});

        if (it != blocksToFind.end())
        {
            int index = std::distance(blocksToFind.begin(), it);
            return blocksToFind[index];
        }
        else
        {
            throw std::out_of_range("Block with id: " + id + " not found in provided set.");
        }
    }

    bool ISimulationBlock::IsBlockFreeSource() const
    {
        if (this->GetOutputPorts().size() == 0)
        {
            return false;
        }
        
        std::vector<std::shared_ptr<InputPort>> inputPorts = this->GetInputPorts();
        bool areAllInputsNotDirectFeedthrough = true;
        for (int j = 0; j < inputPorts.size(); j++)
        {
            areAllInputsNotDirectFeedthrough &= !inputPorts[j]->HasDirectFeedthrough();
        }
        if (areAllInputsNotDirectFeedthrough)
        {
            return true;
        }
        else
        {
            return false;
        }
    }

    bool ISimulationBlock::IsInputDirectBlockChainEnd(int inputIndex) const
    {
        if (this->GetOutputPorts().size() == 0 || !this->GetInputPorts()[inputIndex]->HasDirectFeedthrough())
        {
            return true;
        }
        else
        {
            return false;
        }
    } 

    int ISimulationBlock::GetInputPortNumber() const
    {
        return this->inputPortNumber;
    }

    int ISimulationBlock::GetOutputPortNumber() const
    {
        return this->outputPortNumber;
    }

    const std::vector<PortTypeMetadata>& ISimulationBlock::GetInputPortTypes() const
    {
        return this->inputPortTypes;
    }

    const std::vector<PortTypeMetadata>& ISimulationBlock::GetOutputPortTypes() const
    {
        return this->outputPortTypes;
    }

    void ISimulationBlock::NotifyEvent(std::shared_ptr<PySysLinkBase::BlockEvent> blockEvent) const
    {
        this->blockEventsHandler->BlockEventCallback(blockEvent);
    }

    const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>> ISimulationBlock::ComputeOutputsOfBlock(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime, bool isMinorStep)
    {
        const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>> outputPorts = this->RunOperation(currentTime, [&] { return this->_ComputeOutputsOfBlock(sampleTime, currentTime, isMinorStep); });

        if (!isMinorStep)
        {
            for (const auto& callback : this->calculateOutputCallbacks)
            {
                callback(this->id, outputPorts, sampleTime, currentTime);
            }
        }

        return outputPorts;
    }

    void ISimulationBlock::NotifyReadInputs(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime)
    {
        for (const auto& callback : this->readInputCallbacks)
        {
            callback(this->id, this->GetInputPorts(), sampleTime, currentTime);
        }
    }

    void ISimulationBlock::RegisterReadInputsCallbacks(std::function<void (const std::string, const std::vector<std::shared_ptr<PySysLinkBase::InputPort>>, std::shared_ptr<PySysLinkBase::SampleTime>, double)> callback)
    {
        this->readInputCallbacks.push_back(callback);
    }

    void ISimulationBlock::RegisterCalculateOutputCallbacks(std::function<void (const std::string, const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>>, std::shared_ptr<PySysLinkBase::SampleTime>, double)> callback)
    {
        this->calculateOutputCallbacks.push_back(callback);
    }
    
    void ISimulationBlock::RegisterUpdateConfigurationValueCallbacks(std::function<void (const std::string, const std::string, const ConfigurationValue)> callback)

    {
        this->updateConfigurationValueCallbacks.push_back(callback);
    }

    bool ISimulationBlock::TryUpdateConfigurationValue(std::string keyName, ConfigurationValue value)
    {
        bool keyChanged = this->_TryUpdateConfigurationValue(keyName, value);
        if (keyChanged)
        {
            for (const auto& callback : this->updateConfigurationValueCallbacks)
            {
                callback(this->id, keyName, value);
            }
        }
        return keyChanged;
    }





} // namespace PySysLinkBase
