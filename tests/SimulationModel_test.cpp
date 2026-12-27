#include <gtest/gtest.h>
#include <PySysLinkBase/SimulationModel.h>
#include <PySysLinkBase/IBlockFactory.h>
#include <PySysLinkBase/BlockEventsHandler.h>
#include <PySysLinkBase/SpdlogManager.h>
#include <algorithm>
#include <map>
#include <memory>
#include <string>

#include "DummySimulationBlock.h"
#include "DummyBlockFactory.h"
#include "ModelParserTestFixture.h"

// Test that GetConnectedPorts returns a non-empty result for a given block and output port index.
TEST_F(ModelParserTestFixture, GetConnectedPortsTest) {
    // Assume the dummy block "dummy1" (index 0) has a connection from its output.
    auto connectedPorts = simulationModel->GetConnectedPorts(simulationModel->simulationBlocks[0], 0);
    EXPECT_FALSE(connectedPorts.empty()) << "Connected ports for dummy1 should not be empty.";
}

TEST_F(ModelParserTestFixture, GetConnectedPortsTestFalse) {
    // Assume the dummy block "dummy1" (index 0) has a connection from its output.
    auto connectedPorts = simulationModel->GetConnectedPorts(simulationModel->simulationBlocks[2], 0);
    EXPECT_TRUE(connectedPorts.empty()) << "Connected ports for dummy3 should be empty.";
}

// Test that GetConnectedBlocks returns a pair with non-empty block list and matching port index list.
TEST_F(ModelParserTestFixture, GetConnectedBlocksTest) {
    auto result = simulationModel->GetConnectedBlocks(simulationModel->simulationBlocks[0], 0);
    const auto& connectedBlocks = std::get<0>(result);
    const auto& portIndices = std::get<1>(result);
    EXPECT_FALSE(connectedBlocks.empty()) << "Connected blocks for dummy1 should not be empty.";
    EXPECT_EQ(connectedBlocks.size(), portIndices.size()) << "Mismatch in the number of connected blocks and port indices.";
}

// Test that GetOriginBlock returns the expected origin block given a sink block and an input port index.
TEST_F(ModelParserTestFixture, GetOriginBlockTest) {
    // In our dummy configuration, we assume that dummy2's input (port index 0) originates from dummy1.
    auto originBlock = simulationModel->GetOriginBlock(simulationModel->simulationBlocks[1], 0);
    ASSERT_NE(originBlock, nullptr);
    EXPECT_EQ(originBlock->GetId(), "dummy1") << "The origin block for dummy2's input port 0 should be dummy1.";
}

TEST_F(ModelParserTestFixture, OrderedBlocksHaveEveryBlockAfterItsOrigins) {
    auto orderedBlocks = simulationModel->GetOrderedBlocks();
    ASSERT_EQ(orderedBlocks.size(), simulationModel->simulationBlocks.size());
    auto position = [&](const std::shared_ptr<PySysLinkBase::ISimulationBlock>& block) {
        return std::find(orderedBlocks.begin(), orderedBlocks.end(), block) - orderedBlocks.begin();
    };
    for (const auto& link : simulationModel->portLinks) {
        EXPECT_LT(position(link->originBlock), position(link->sinkBlock));
    }
}

TEST_F(ModelParserTestFixture, AlgebraicLoopIsReported) {
    std::vector<std::shared_ptr<PySysLinkBase::ISimulationBlock>> blocks;
    for (const std::string id : {"loop1", "loop2"}) {
        const std::vector<std::string> types = {"FullySupportedSignalValue.double"};
        blocks.push_back(std::make_shared<DummySimulationBlock>(std::map<std::string, PySysLinkBase::ConfigurationValue>{
            {"Id", id}, {"Name", id}, {"InputPortNumber", 1}, {"OutputPortNumber", 1}, {"InputPortTypes", types}, {"OutputPortTypes", types}
        }, simulationModel->blockEventsHandler));
    }
    std::vector<std::shared_ptr<PySysLinkBase::PortLink>> links = {
        std::make_shared<PySysLinkBase::PortLink>(blocks[0], blocks[1], 0, 0),
        std::make_shared<PySysLinkBase::PortLink>(blocks[1], blocks[0], 0, 0)};
    PySysLinkBase::SimulationModel model(blocks, links, simulationModel->blockEventsHandler);
    try {
        model.GetOrderedBlocks();
        FAIL() << "The algebraic loop was not found.";
    }
    catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("loop1"), std::string::npos) << error.what();
        EXPECT_NE(std::string(error.what()).find("loop2"), std::string::npos) << error.what();
    }
}

TEST_F(ModelParserTestFixture, WrongLinksAreReported) {
    using PySysLinkBase::PortLink;
    const auto& blocks = simulationModel->simulationBlocks;
    EXPECT_NO_THROW(simulationModel->CheckLinks());

    auto check = [&](std::vector<std::shared_ptr<PortLink>> links) {
        PySysLinkBase::SimulationModel(blocks, links, simulationModel->blockEventsHandler).CheckLinks();
    };
    EXPECT_NO_THROW(check({})); // The disconnected inputs are only a warning
    EXPECT_THROW(check({std::make_shared<PortLink>(blocks[0], blocks[1], 1, 0)}), std::out_of_range);
    EXPECT_THROW(check({std::make_shared<PortLink>(blocks[0], blocks[1], 0, 1)}), std::out_of_range);
    const auto link = std::make_shared<PortLink>(blocks[0], blocks[1], 0, 0);
    EXPECT_THROW(check({link, link}), std::runtime_error);
}

// Test that PropagateSampleTimes sets a non-null sample time for each block.
TEST_F(ModelParserTestFixture, PropagateSampleTimesTest) {
    simulationModel->PropagateSampleTimes();
    for (const auto& block : simulationModel->simulationBlocks) {
        EXPECT_NE(block->GetSampleTime(), nullptr) << "Each block should have a non-null sample time after propagation.";
    }
}

// Sample times of blocks that are connected directly, being some continuous and others discrete
class MixedSampleTimesTest : public ModelParserTestFixture {
protected:
    using SampleTime = PySysLinkBase::SampleTime;
    using Type = PySysLinkBase::SampleTimeType;

    class Block : public DummySimulationBlock {
    private:
        std::shared_ptr<SampleTime> sampleTime;
    public:
        Block(const std::string& id, std::shared_ptr<SampleTime> sampleTime, int inputs, int outputs, std::shared_ptr<PySysLinkBase::IBlockEventsHandler> handler)
            : DummySimulationBlock({
                {"Id", id}, {"Name", id}, {"InputPortNumber", inputs}, {"OutputPortNumber", outputs},
                {"InputPortTypes", std::vector<std::string>(inputs, "FullySupportedSignalValue.double")},
                {"OutputPortTypes", std::vector<std::string>(outputs, "FullySupportedSignalValue.double")}
            }, handler, inputs, outputs), sampleTime(sampleTime) {}
        const std::shared_ptr<SampleTime> GetSampleTime() const override { return sampleTime; }
        void SetSampleTime(std::shared_ptr<SampleTime> newSampleTime) override { sampleTime = newSampleTime; }
    };

    std::vector<std::shared_ptr<PySysLinkBase::ISimulationBlock>> blocks;
    std::vector<std::shared_ptr<PySysLinkBase::PortLink>> links;

    std::shared_ptr<PySysLinkBase::ISimulationBlock> Add(const std::string& id, std::shared_ptr<SampleTime> sampleTime, int inputs, int outputs) {
        blocks.push_back(std::make_shared<Block>(id, sampleTime, inputs, outputs, simulationModel->blockEventsHandler));
        return blocks.back();
    }
    void Link(std::shared_ptr<PySysLinkBase::ISimulationBlock> origin, std::shared_ptr<PySysLinkBase::ISimulationBlock> sink, int sinkPort = 0) {
        links.push_back(std::make_shared<PySysLinkBase::PortLink>(origin, sink, 0, sinkPort));
    }
    void Propagate() {
        PySysLinkBase::SimulationModel(blocks, links, simulationModel->blockEventsHandler).PropagateSampleTimes();
    }

    static std::shared_ptr<SampleTime> Continuous() { return std::make_shared<SampleTime>(Type::continuous, 1); }
    static std::shared_ptr<SampleTime> Discrete(double period) { return std::make_shared<SampleTime>(Type::discrete, period); }
    static std::shared_ptr<SampleTime> Inherited(std::vector<Type> types) { return std::make_shared<SampleTime>(Type::inherited, types); }
};

TEST_F(MixedSampleTimesTest, OneOutputToContinuousAndDiscrete) {
    auto source = Add("source", Continuous(), 0, 1);
    auto function = Add("function", Inherited({Type::continuous, Type::discrete}), 1, 1);
    auto integrator = Add("integrator", Continuous(), 1, 0);
    auto delay = Add("delay", Discrete(0.5), 1, 0);
    Link(source, function);
    Link(function, integrator);
    Link(function, delay);
    Propagate();
    EXPECT_EQ(function->GetSampleTime()->GetSampleTimeType(), Type::continuous);
    EXPECT_EQ(delay->GetSampleTime()->GetDiscreteSampleTime(), 0.5);
}

TEST_F(MixedSampleTimesTest, ContinuousAndDiscreteInputs) {
    auto discrete = Add("discrete", Discrete(0.5), 0, 1);
    auto continuous = Add("continuous", Continuous(), 0, 1);
    auto adder = Add("adder", Inherited({Type::continuous, Type::discrete}), 2, 0);
    auto accumulator = Add("accumulator", Inherited({Type::discrete}), 2, 0);
    for (const auto& sink : {adder, accumulator}) {
        Link(discrete, sink, 0);
        Link(continuous, sink, 1);
    }
    Propagate();
    EXPECT_EQ(adder->GetSampleTime()->GetSampleTimeType(), Type::continuous);
    ASSERT_EQ(accumulator->GetSampleTime()->GetSampleTimeType(), Type::discrete);
    EXPECT_EQ(accumulator->GetSampleTime()->GetDiscreteSampleTime(), 0.5);
}

TEST_F(MixedSampleTimesTest, InheritanceErrorNamesTheBlock) {
    auto source = Add("source", Continuous(), 0, 1);
    auto delay = Add("my_delay", Inherited({Type::discrete}), 1, 0);
    Link(source, delay);
    try {
        Propagate();
        FAIL() << "A discrete block can not inherit a continuous sample time.";
    }
    catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("my_delay"), std::string::npos) << error.what();
    }
}
