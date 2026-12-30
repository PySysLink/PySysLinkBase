#include <gtest/gtest.h>
#include <fstream>
#include <PySysLinkBase/ModelParser.h>
#include <PySysLinkBase/IBlockFactory.h>
#include <PySysLinkBase/BlockEventsHandler.h>
#include <PySysLinkBase/SpdlogManager.h>
#include <map>
#include <memory>
#include <string>

#include "DummySimulationBlock.h"
#include "DummyBlockFactory.h"
#include "ModelParserTestFixture.h"



// Test that the simulation model is not null.
TEST_F(ModelParserTestFixture, SimulationModelNotNull) {
    ASSERT_NE(simulationModel, nullptr) << "The simulation model should not be null.";
}

// Test that simulation blocks are present.
TEST_F(ModelParserTestFixture, SimulationModelHasBlocks) {
    auto simulationBlocks = simulationModel->simulationBlocks;
    EXPECT_FALSE(simulationBlocks.empty()) << "The simulation model should contain at least one block.";
}

// Test that the simulation model has the correct number of blocks.
TEST_F(ModelParserTestFixture, SimulationModelHasCorrectNumberOfBlocks) {
    auto simulationBlocks = simulationModel->simulationBlocks;
    EXPECT_EQ(simulationBlocks.size(), 3) << "The simulation model should contain exactly 3 blocks.";
}

// Test that the simulation model has the correct number of links.
TEST_F(ModelParserTestFixture, SimulationModelHasCorrectNumberOfLinks) {
    auto portLinks = simulationModel->portLinks;
    EXPECT_EQ(portLinks.size(), 2) << "The simulation model should contain exactly 2 links.";
}

// Test that the simulation model contains the expected blocks.
TEST_F(ModelParserTestFixture, SimulationModelContainsExpectedBlocks) {
    auto simulationBlocks = simulationModel->simulationBlocks;
    EXPECT_EQ(simulationBlocks[0]->GetId(), "dummy1") << "The first block should be dummy1.";
    EXPECT_EQ(simulationBlocks[1]->GetId(), "dummy2") << "The second block should be dummy2.";
    EXPECT_EQ(simulationBlocks[2]->GetId(), "dummy3") << "The third block should be dummy3.";
}
TEST(ModelParserMatrixParsing, ParsesMatlabStyleMatrixStrings) {
    YAML::Node node = YAML::Load("\"[1,2;3,4]\"");
    auto parsed = PySysLinkBase::ModelParser::YamlToConfigurationValue(node, "matrix<int>");

    const auto& matrix = std::get<PySysLinkBase::IntMatrix>(parsed);
    ASSERT_EQ(matrix.rows(), 2);
    ASSERT_EQ(matrix.cols(), 2);
    EXPECT_EQ(matrix(0, 0), 1);
    EXPECT_EQ(matrix(0, 1), 2);
    EXPECT_EQ(matrix(1, 0), 3);
    EXPECT_EQ(matrix(1, 1), 4);
}

TEST(ModelParserMatrixParsing, ParsesComplexMatlabStyleMatrixStrings) {
    YAML::Node node = YAML::Load("\"[1+2i, 3; 4-5j, 6]\"");
    auto parsed = PySysLinkBase::ModelParser::YamlToConfigurationValue(node, "matrix<complex_double>");

    const auto& matrix = std::get<PySysLinkBase::ComplexMatrix>(parsed);
    ASSERT_EQ(matrix.rows(), 2);
    ASSERT_EQ(matrix.cols(), 2);
    EXPECT_EQ(matrix(0, 0), std::complex<double>(1.0, 2.0));
    EXPECT_EQ(matrix(0, 1), std::complex<double>(3.0, 0.0));
    EXPECT_EQ(matrix(1, 0), std::complex<double>(4.0, -5.0));
    EXPECT_EQ(matrix(1, 1), std::complex<double>(6.0, 0.0));
}

TEST(ModelParserMatrixParsing, ParsesVectorOfMatlabStyleMatrixStrings) {
    YAML::Node node = YAML::Load("- \"[1 2; 3 4]\"\n- \"[5 6; 7 8]\"");
    auto parsed = PySysLinkBase::ModelParser::YamlToConfigurationValue(node, "vector<matrix<int>>");

    const auto& matrices = std::get<std::vector<PySysLinkBase::IntMatrix>>(parsed);
    ASSERT_EQ(matrices.size(), 2);
    EXPECT_EQ(matrices[0](1, 1), 4);
    EXPECT_EQ(matrices[1](0, 1), 6);
}

namespace
{
    template <typename T>
    T Parse(const std::string& text, const std::string& type)
    {
        return std::get<T>(PySysLinkBase::ModelParser::YamlToConfigurationValue(YAML::Load(text), type));
    }
}

TEST_F(ModelParserTestFixture, ParsesEveryExplicitType) {
    using Complex = std::complex<double>;
    EXPECT_EQ(Parse<int>("5", "int"), 5);
    EXPECT_EQ(Parse<double>("5", "double"), 5.0);
    EXPECT_EQ(Parse<double>("1e-3", "double"), 1e-3);
    EXPECT_EQ(Parse<bool>("true", "bool"), true);
    EXPECT_EQ(Parse<std::string>("5", "string"), "5");
    EXPECT_EQ(Parse<std::vector<int>>("[1, 2]", "vector<int>"), (std::vector<int>{1, 2}));
    EXPECT_EQ(Parse<std::vector<double>>("[]", "vector<double>"), std::vector<double>{});
    EXPECT_EQ(Parse<std::vector<bool>>("[true, false]", "vector<bool>"), (std::vector<bool>{true, false}));
    EXPECT_EQ(Parse<std::vector<std::string>>("[a, '1']", "vector<string>"), (std::vector<std::string>{"a", "1"}));
    EXPECT_EQ(Parse<std::vector<Complex>>("['1+2j', 3]", "vector<complex_double>"), (std::vector<Complex>{{1, 2}, 3}));
    EXPECT_THROW(Parse<int>("5", "unknown"), std::runtime_error);
    EXPECT_THROW(Parse<int>("text", "int"), YAML::Exception);
}

TEST_F(ModelParserTestFixture, ParsesComplexNumbers) {
    using Complex = std::complex<double>;
    const std::vector<std::pair<std::string, Complex>> cases = {
        {"1.5", {1.5, 0}}, {"2j", {0, 2}}, {"-2i", {0, -2}}, {"j", {0, 1}}, {"-j", {0, -1}}, {"1+2j", {1, 2}}, {"(1-2j)", {1, -2}},
        {"1 + 2i", {1, 2}}, {"1+j", {1, 1}}, {"1-i", {1, -1}}, {"1e-3-2E+2j", {1e-3, -200}}, {"-1.5-0.5j", {-1.5, -0.5}}};
    for (const auto& [text, expected] : cases) {
        EXPECT_EQ(PySysLinkBase::ModelParser::ParseComplex(text), expected) << text;
    }
    for (const std::string text : {"", "text", "1+2", "1+2jj", "1.5x", "()"}) {
        EXPECT_ANY_THROW(PySysLinkBase::ModelParser::ParseComplex(text)) << text;
    }
}

TEST_F(ModelParserTestFixture, ParsesMatrixFormats) {
    const auto expected = (PySysLinkBase::DoubleMatrix(2, 2) << 1, -2, 3.5, 4).finished();
    for (const std::string text : {"[[1, -2], [3.5, 4]]", "'[[1, -2], [3.5, 4]]'", "'[1, -2; 3.5, 4]'", "'[1 -2; 3.5 4]'", "'[ 1  -2 ;  3.5 4 ]'"}) {
        EXPECT_EQ(Parse<PySysLinkBase::DoubleMatrix>(text, "matrix<double>"), expected) << text;
    }
    EXPECT_EQ(Parse<PySysLinkBase::DoubleMatrix>("'[1, 2]'", "matrix<double>"), (PySysLinkBase::DoubleMatrix(1, 2) << 1, 2).finished());
    EXPECT_EQ(Parse<PySysLinkBase::DoubleMatrix>("[1, 2]", "matrix<double>"), (PySysLinkBase::DoubleMatrix(1, 2) << 1, 2).finished());
    for (const std::string text : {"'[1, 2; 3]'", "'[[1, 2], [3]]'", "[[1, 2], [3]]", "'1, 2'", "'[]'", "[]", "'[1, a]'", "'[1, 2;]'", "'[[1, 2], [3, 4]'", "'[[1, 2]] x'"}) {
        EXPECT_ANY_THROW(Parse<PySysLinkBase::DoubleMatrix>(text, "matrix<double>")) << text;
    }
}

TEST_F(ModelParserTestFixture, ReportsWrongModels) {
    using PySysLinkBase::ModelParser;
    EXPECT_THROW(ModelParser::ParseFromYaml("/missing.yaml", blockFactories, blockEventsHandler), std::runtime_error);
    EXPECT_THROW(ModelParser::ParseFromYaml(yamlFile, {}, blockEventsHandler), std::invalid_argument);
    EXPECT_THROW(ModelParser::ParseConfigurationKey("WithoutType"), std::runtime_error);

    // The errors of the blocks have their name, class and id
    const std::string wrongBlock = testing::TempDir() + "wrong_block.yaml";
    std::ofstream(wrongBlock) << "Blocks:\n  - {'BlockType[string]': dummy, 'BlockClass[string]': dummy/Unknown, 'Id[string]': id1, 'Name[string]': name1}\nLinks: []\n";
    try {
        ModelParser::ParseFromYaml(wrongBlock, blockFactories, blockEventsHandler);
        FAIL() << "The unknown block class was not found.";
    }
    catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("Error creating block 'name1' (dummy/Unknown, id id1): "), std::string::npos) << error.what();
    }
}
