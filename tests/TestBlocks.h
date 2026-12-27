#ifndef TEST_BLOCKS_H
#define TEST_BLOCKS_H

#include <PySysLinkBase/BlockEventsHandler.h>
#include <PySysLinkBase/ContinuousAndOde/ISimulationBlockWithContinuousStates.h>
#include <PySysLinkBase/PortsAndSignalValues/SignalValue.h>
#include <PySysLinkBase/SimulationManager.h>
#include <PySysLinkBase/SimulationModel.h>
#include <PySysLinkBase/SpdlogManager.h>
#include <spdlog/spdlog.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Blocks of doubles to build small systems, without any plugin
namespace TestBlocks
{
    using namespace PySysLinkBase;
    using Values = std::vector<double>;
    using TimedValues = std::vector<std::pair<double, double>>; // time, value

    inline std::shared_ptr<SampleTime> Continuous(int group = 0) { return std::make_shared<SampleTime>(SampleTimeType::continuous, group); }
    inline std::shared_ptr<SampleTime> Discrete(double period) { return std::make_shared<SampleTime>(SampleTimeType::discrete, period); }
    inline std::shared_ptr<SampleTime> Constant() { return std::make_shared<SampleTime>(SampleTimeType::constant); }
    inline std::shared_ptr<SampleTime> Inherited()
    {
        return std::make_shared<SampleTime>(SampleTimeType::inherited, std::vector<SampleTimeType>{SampleTimeType::continuous, SampleTimeType::discrete, SampleTimeType::constant});
    }

    inline std::map<std::string, ConfigurationValue> Configuration(const std::string& id, int inputs, int outputs)
    {
        const std::string type = "FullySupportedSignalValue.double";
        return {
            {"Id", id}, {"Name", id}, {"InputPortNumber", inputs}, {"OutputPortNumber", outputs},
            {"InputPortTypes", std::vector<std::string>(inputs, type)}, {"OutputPortTypes", std::vector<std::string>(outputs, type)}
        };
    }

    // Ports and sample time of the blocks. Base is ISimulationBlock or ISimulationBlockWithContinuousStates.
    template <typename Base>
    class PortsBlock : public Base
    {
        protected:
            std::shared_ptr<SampleTime> sampleTime;
            std::vector<std::shared_ptr<InputPort>> inputPorts;
            std::vector<std::shared_ptr<OutputPort>> outputPorts;

            Values GetInputs() const
            {
                Values values;
                for (const auto& port : this->inputPorts)
                {
                    values.push_back(port->GetValue()->template TryCastToTyped<double>()->GetPayload());
                }
                return values;
            }

            void SetOutput(double value)
            {
                for (const auto& port : this->outputPorts)
                {
                    port->SetValue(std::make_shared<SignalValue<double>>(value));
                }
            }

        public:
            TimedValues computed; // Outputs at the major steps

            PortsBlock(const std::string& id, std::shared_ptr<SampleTime> sampleTime, int inputs, int outputs, bool hasDirectFeedthrough, std::shared_ptr<IBlockEventsHandler> handler)
                : Base(Configuration(id, inputs, outputs), handler), sampleTime(sampleTime)
            {
                for (int i = 0; i < inputs; i++)
                {
                    this->inputPorts.push_back(std::make_shared<InputPort>(hasDirectFeedthrough, std::make_shared<SignalValue<double>>(0.0)));
                }
                for (int i = 0; i < outputs; i++)
                {
                    this->outputPorts.push_back(std::make_shared<OutputPort>(std::make_shared<SignalValue<double>>(0.0)));
                }
            }

            const std::shared_ptr<SampleTime> GetSampleTime() const override { return this->sampleTime; }
            void SetSampleTime(std::shared_ptr<SampleTime> newSampleTime) override { this->sampleTime = newSampleTime; }
            std::vector<std::shared_ptr<InputPort>> GetInputPorts() const override { return this->inputPorts; }
            const std::vector<std::shared_ptr<OutputPort>> GetOutputPorts() const override { return this->outputPorts; }
            bool _TryUpdateConfigurationValue(std::string, ConfigurationValue) override { return false; }

            virtual double Output(double time) = 0;

            const std::vector<std::shared_ptr<OutputPort>> _ComputeOutputsOfBlock(const std::shared_ptr<SampleTime>, double currentTime, bool isMinorStep = false) override
            {
                const double value = this->Output(currentTime);
                this->SetOutput(value);
                if (!isMinorStep)
                {
                    this->computed.push_back({currentTime, value});
                }
                return this->outputPorts;
            }
    };

    // Any function of the inputs and time. The function without outputs is a sink that records its input.
    class Function : public PortsBlock<ISimulationBlock>
    {
        public:
            std::function<double(const Values&, double)> function;
            std::function<double(const Values&, double)> zeroCrossing;

            Function(const std::string& id, std::shared_ptr<SampleTime> sampleTime, int inputs, int outputs, std::function<double(const Values&, double)> function, std::shared_ptr<IBlockEventsHandler> handler)
                : PortsBlock(id, sampleTime, inputs, outputs, true, handler), function(function) {}

            double Output(double time) override { return this->function(this->GetInputs(), time); }

            const std::vector<std::pair<double, double>> GetEvents(const std::shared_ptr<SampleTime>, double eventTime, std::vector<double>, bool = false) const override
            {
                return this->zeroCrossing ? std::vector<std::pair<double, double>>{{this->zeroCrossing(this->GetInputs(), eventTime), 0.0}} : std::vector<std::pair<double, double>>{};
            }
    };

    class Integrator : public PortsBlock<ISimulationBlockWithContinuousStates>
    {
        private:
            double state;
        public:
            Integrator(const std::string& id, double initialValue, std::shared_ptr<IBlockEventsHandler> handler, int group = 0)
                : PortsBlock(id, Continuous(group), 1, 1, false, handler), state(initialValue) {}

            double Output(double) override { return this->state; }
            const std::vector<double> GetContinuousStates() const override { return {this->state}; }
            void SetContinuousStates(std::vector<double> newStates) override { this->state = newStates.at(0); }
            const std::vector<double> GetContinuousStateDerivatives(const std::shared_ptr<SampleTime>, double) const override { return this->GetInputs(); }
    };

    class Delay : public PortsBlock<ISimulationBlock>
    {
        private:
            double memory;
        public:
            Delay(const std::string& id, double initialValue, std::shared_ptr<SampleTime> sampleTime, std::shared_ptr<IBlockEventsHandler> handler)
                : PortsBlock(id, sampleTime, 1, 1, false, handler), memory(initialValue) {}

            double Output(double) override { return this->memory; }
            void UpdateStates(const std::shared_ptr<SampleTime>, double) override { this->memory = this->GetInputs()[0]; }
    };

    // Builds and runs a system
    class System
    {
        public:
            std::shared_ptr<BlockEventsHandler> handler = std::make_shared<BlockEventsHandler>();
            std::vector<std::shared_ptr<ISimulationBlock>> blocks;
            std::vector<std::shared_ptr<PortLink>> links;
            std::shared_ptr<SimulationOptions> options = std::make_shared<SimulationOptions>();

            System(double stopTime, std::map<std::string, ConfigurationValue> solver = {{"Type", std::string("odeint")}, {"ControlledSolver", std::string("runge_kutta_dopri5")}})
            {
                if (!spdlog::get("default_pysyslink"))
                {
                    SpdlogManager::ConfigureDefaultLogger();
                }
                SpdlogManager::SetLogLevel(LogLevel::off);
                this->options->startTime = 0.0;
                this->options->stopTime = stopTime;
                this->options->solversConfiguration["default"] = solver;
            }

            template <typename Block>
            std::shared_ptr<Block> Add(std::shared_ptr<Block> block)
            {
                this->blocks.push_back(block);
                return block;
            }

            std::shared_ptr<Function> AddFunction(const std::string& id, std::shared_ptr<SampleTime> sampleTime, int inputs, std::function<double(const Values&, double)> function)
            {
                return this->Add(std::make_shared<Function>(id, sampleTime, inputs, 1, function, this->handler));
            }

            std::shared_ptr<Function> AddSink(const std::string& id, std::shared_ptr<SampleTime> sampleTime = Inherited())
            {
                return this->Add(std::make_shared<Function>(id, sampleTime, 1, 0, [](const Values& inputs, double) { return inputs[0]; }, this->handler));
            }

            std::shared_ptr<Integrator> AddIntegrator(const std::string& id, double initialValue, int group = 0)
            {
                return this->Add(std::make_shared<Integrator>(id, initialValue, this->handler, group));
            }

            std::shared_ptr<Delay> AddDelay(const std::string& id, double initialValue, std::shared_ptr<SampleTime> sampleTime = Inherited())
            {
                return this->Add(std::make_shared<Delay>(id, initialValue, sampleTime, this->handler));
            }

            void Link(const std::shared_ptr<ISimulationBlock>& origin, const std::shared_ptr<ISimulationBlock>& sink, int sinkPort = 0)
            {
                this->links.push_back(std::make_shared<PortLink>(origin, sink, 0, sinkPort));
            }

            std::shared_ptr<SimulationManager> CreateManager()
            {
                auto model = std::make_shared<SimulationModel>(this->blocks, this->links, this->handler);
                model->GetOrderedBlocks();
                model->PropagateSampleTimes();
                return std::make_shared<SimulationManager>(model, this->options);
            }

            std::shared_ptr<SimulationOutput> Run()
            {
                return this->CreateManager()->RunSimulation();
            }
    };

    inline Values Times(const TimedValues& signal)
    {
        Values times;
        for (const auto& [time, value] : signal)
        {
            times.push_back(time);
        }
        return times;
    }

    inline Values Payloads(const TimedValues& signal)
    {
        Values values;
        for (const auto& [time, value] : signal)
        {
            values.push_back(value);
        }
        return values;
    }
}

#endif /* TEST_BLOCKS_H */
