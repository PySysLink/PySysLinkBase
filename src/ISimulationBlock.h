#ifndef SRC_ISIMULATION_BLOCK
#define SRC_ISIMULATION_BLOCK

#include <string>
#include <vector>
#include <memory>
#include "PortsAndSignalValues/InputPort.h"
#include "PortsAndSignalValues/OutputPort.h"
#include "PortsAndSignalValues/PortTypeMetadata.h"
#include "SampleTime.h"
#include <sstream>
#include <stdexcept>
#include <map>
#include "ConfigurationValue.h"
#include "BlockEvents/BlockEvent.h"
#include "IBlockEventsHandler.h"

namespace PySysLinkBase
{
    // Time hits at offset + k * period, for k = 0, 1, 2...
    struct PeriodicEvent
    {
        double period;
        double offset; // Absolute time of the first one. The ones before the start of the simulation are ignored.
    };

    class ISimulationBlock {        
    protected:
        std::shared_ptr<IBlockEventsHandler> blockEventsHandler;
        
        std::string name;
        std::string id;
        std::string description;

        int inputPortNumber;
        int outputPortNumber;

        std::vector<PortTypeMetadata> inputPortTypes;
        std::vector<PortTypeMetadata> outputPortTypes;

        std::vector<std::function<void (const std::string, const std::vector<std::shared_ptr<PySysLinkBase::InputPort>>, std::shared_ptr<PySysLinkBase::SampleTime>, double)>> readInputCallbacks;
        std::vector<std::function<void (const std::string, const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>>, std::shared_ptr<PySysLinkBase::SampleTime>, double)>> calculateOutputCallbacks;
        std::vector<std::function<void (const std::string, const std::string, const ConfigurationValue)>> updateConfigurationValueCallbacks;
    public:
        const std::string GetId() const;
        const std::string GetName() const;

        // How the messages name a block: 'name' (class, id ...). The name and the class are for the user, and the id is the
        // only unique one.
        const std::string& GetDescription() const;
        static std::string Describe(const std::map<std::string, ConfigurationValue>& blockConfiguration);

        // The engine calls the code of the blocks through this function, so that their errors say which block it was.
        // The blocks do not need to name themselves.
        template <typename Operation>
        decltype(auto) RunOperation(double time, Operation&& operation) const
        {
            try
            {
                return operation();
            }
            catch (const std::exception& error)
            {
                std::ostringstream message;
                message << "Error in block " << this->description << " at time " << time << ": " << error.what();
                throw std::runtime_error(message.str());
            }
        }

        ISimulationBlock(std::map<std::string, ConfigurationValue> blockConfiguration, std::shared_ptr<IBlockEventsHandler> blockEventsHandler);
        virtual ~ISimulationBlock() = default;

        const virtual std::shared_ptr<SampleTime> GetSampleTime() const = 0;
        virtual void SetSampleTime(std::shared_ptr<SampleTime> sampleTime) = 0;

        virtual std::vector<std::shared_ptr<PySysLinkBase::InputPort>> GetInputPorts() const = 0;
        virtual const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>> GetOutputPorts() const = 0;

        int GetInputPortNumber() const;
        int GetOutputPortNumber() const;

        const std::vector<PortTypeMetadata>& GetInputPortTypes() const;
        const std::vector<PortTypeMetadata>& GetOutputPortTypes() const;

        const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>> ComputeOutputsOfBlock(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime, bool isMinorStep=false);
        virtual const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>> _ComputeOutputsOfBlock(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime, bool isMinorStep=false) = 0;

        // Called once for each time hit of the block, after the outputs of all the blocks have been computed. The inputs
        // are the ones for currentTime, whatever the order of the blocks is, so this is the place to update the memory
        // of a block. The outputs for currentTime must not change.
        virtual void UpdateStates(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime) {}

        bool IsBlockFreeSource() const;
        bool IsInputDirectBlockChainEnd(int inputIndex) const;

        void NotifyEvent(std::shared_ptr<PySysLinkBase::BlockEvent> blockEvent) const;
        bool TryUpdateConfigurationValue(std::string keyName, ConfigurationValue value);
        virtual bool _TryUpdateConfigurationValue(std::string keyName, ConfigurationValue value) = 0;

        static std::shared_ptr<ISimulationBlock> FindBlockById(std::string id, const std::vector<std::shared_ptr<ISimulationBlock>>& blocksToFind);

        // Calls the callbacks of the inputs. It has to be called when the outputs of all the blocks are computed, because the
        // blocks without direct feedthrough compute their outputs before their inputs have the value of the current time.
        void NotifyReadInputs(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime);

        void RegisterReadInputsCallbacks(std::function<void (const std::string, const std::vector<std::shared_ptr<PySysLinkBase::InputPort>>, std::shared_ptr<PySysLinkBase::SampleTime>, double)> callback);
        void RegisterCalculateOutputCallbacks(std::function<void (const std::string, const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>>, std::shared_ptr<PySysLinkBase::SampleTime>, double)> callback);
        void RegisterUpdateConfigurationValueCallbacks(std::function<void (const std::string, const std::string, const ConfigurationValue)> callback);

        virtual const std::vector<std::pair<double, double>> GetEvents(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double eventTime, std::vector<double> eventTimeStates, bool includeKnownEvents=false) const
        {
            return {};
        }

        // Times where the solver has to make a time hit, for the events that happen once or a few times.
        virtual const std::vector<double> GetKnownEvents(const std::shared_ptr<PySysLinkBase::SampleTime> resolvedSampleTime, double simulationStartTime, double simulationEndTime) const
        {
            return {};
        }

        // The same for the events that repeat until the end of the simulation. The solver computes each one when it is
        // needed, instead of having a list with all of them.
        virtual const std::vector<PeriodicEvent> GetPeriodicKnownEvents(const std::shared_ptr<PySysLinkBase::SampleTime> resolvedSampleTime, double simulationStartTime) const
        {
            return {};
        }
    };
}

#endif /* SRC_ISIMULATION_BLOCK */
