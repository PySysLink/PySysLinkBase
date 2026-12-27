// Tests/test_model_parser.cpp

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

// Test that PropagateSampleTimes sets a non-null sample time for each block.
TEST_F(ModelParserTestFixture, PropagateSampleTimesTest) {
    simulationModel->PropagateSampleTimes();
    for (const auto& block : simulationModel->simulationBlocks) {
        EXPECT_NE(block->GetSampleTime(), nullptr) << "Each block should have a non-null sample time after propagation.";
    }
}