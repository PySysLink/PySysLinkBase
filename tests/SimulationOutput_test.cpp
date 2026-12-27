#include <gtest/gtest.h>

#include <PySysLinkBase/SimulationOutput.h>
#include <yaml-cpp/yaml.h>
#include <highfive/H5Easy.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>

using namespace PySysLinkBase;

class SimulationOutputTest : public ::testing::Test
{
    protected:
        // Each test runs in its own process, which can be at the same time as the others
        const std::string path = (std::filesystem::temp_directory_path() / (std::string("pysyslink_") + ::testing::UnitTest::GetInstance()->current_test_info()->name())).string();

        void TearDown() override { std::filesystem::remove(this->path); }

        std::string WriteAndRead(const SimulationOutput& output)
        {
            output.WriteJson(this->path);
            std::stringstream text;
            text << std::ifstream(this->path).rdbuf();
            return text.str();
        }
};

TEST_F(SimulationOutputTest, JsonKeepsAllTheDigits)
{
    SimulationOutput output;
    const std::vector<double> values = {0.1, 0.1 + 0.2, 1.0 / 3, 123456.789, 1e-300, -5.0, 3.0};
    for (const double value : values)
    {
        output.InsertFullySupportedValue("Displays", "x", value, 1000 + value);
    }
    const std::string text = this->WriteAndRead(output);
    EXPECT_NE(text.find("[0.1,0.30000000000000004,"), std::string::npos) << text;
    const YAML::Node signal = YAML::Load(text)["Displays"]["x"];
    for (std::size_t i = 0; i < values.size(); i++)
    {
        EXPECT_EQ(signal["values"][i].as<double>(), values[i]);
        EXPECT_EQ(signal["times"][i].as<double>(), 1000 + values[i]);
    }
}

TEST_F(SimulationOutputTest, JsonWritesTheNonFiniteValuesAsPythonDoes)
{
    SimulationOutput output;
    for (const double value : {std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
    {
        output.InsertFullySupportedValue("Displays", "x", value, 0.0);
    }
    EXPECT_NE(this->WriteAndRead(output).find("[Infinity,-Infinity,NaN]"), std::string::npos);
}

TEST_F(SimulationOutputTest, JsonOfEachType)
{
    SimulationOutput output;
    output.InsertFullySupportedValue("Displays", "int", 5, 0.0);
    output.InsertFullySupportedValue("Displays", "bool", true, 0.0);
    output.InsertFullySupportedValue("Displays", "complex", std::complex<double>(1.5, -2), 0.0);
    output.InsertFullySupportedValue("Displays", "text", std::string("a \"quoted\"\nline"), 0.0);
    output.InsertFullySupportedValue("Displays", "matrix", DoubleMatrix((DoubleMatrix(2, 2) << 1, 2.5, 3, 4).finished()), 0.0);
    output.InsertFullySupportedValue("Displays", "bools", BoolMatrix((BoolMatrix(1, 2) << true, false).finished()), 0.0);
    const std::string text = this->WriteAndRead(output);
    for (const std::string expected : {"\"values\": [5]", "\"values\": [true]", "[{\"real\":1.5,\"imag\":-2}]", "[\"a \\\"quoted\\\"\\nline\"]",
                                       "[[[1,2.5],[3,4]]]", "[[[true,false]]]"})
    {
        EXPECT_NE(text.find(expected), std::string::npos) << expected << " is not in:\n" << text;
    }
}

TEST_F(SimulationOutputTest, WithoutSignalsItIsAnEmptyObject)
{
    EXPECT_EQ(YAML::Load(this->WriteAndRead(SimulationOutput())).size(), 0);
}

TEST_F(SimulationOutputTest, JsonThatCanNotBeWrittenIsReported)
{
    EXPECT_THROW(SimulationOutput().WriteJson("/missing_folder/output.json"), std::runtime_error);
}

// More samples than the ones of a chunk (1024)
TEST_F(SimulationOutputTest, Hdf5)
{
    const int samples = 2500;
    {
        SimulationOutput output(true, true, this->path);
        for (int i = 0; i < samples; i++)
        {
            output.InsertFullySupportedValue("Displays", "x", 0.5 * i, 0.1 * i);
        }
    }
    H5Easy::File file(this->path, H5Easy::File::ReadOnly);
    const auto times = H5Easy::load<std::vector<double>>(file, "/Displays/x/times");
    const auto values = H5Easy::load<std::vector<double>>(file, "/Displays/x/values");
    ASSERT_EQ(times.size(), samples);
    ASSERT_EQ(values.size(), samples);
    for (int i = 0; i < samples; i++)
    {
        EXPECT_EQ(times[i], 0.1 * i);
        EXPECT_EQ(values[i], 0.5 * i);
    }
}

TEST_F(SimulationOutputTest, Hdf5OfEachType)
{
    const DoubleMatrix matrix = (DoubleMatrix(2, 3) << 1, 2, 3, 4, 5, 6).finished();
    {
        SimulationOutput output(false, true, this->path);
        for (int i = 0; i < 1030; i++)
        {
            output.InsertFullySupportedValue("Displays", "matrix", DoubleMatrix(matrix * i), i);
            output.InsertFullySupportedValue("Displays", "bool", i % 2 == 0, i);
            output.InsertFullySupportedValue("Displays", "text", std::to_string(i), i);
            output.InsertFullySupportedValue("Displays", "complex", std::complex<double>(i, -i), i);
        }
        EXPECT_TRUE(output.signals.empty()) << "They are only kept in memory with SaveToVectors";
    }
    H5Easy::File file(this->path, H5Easy::File::ReadOnly);
    const auto matrices = file.getDataSet("/Displays/matrix/values").read<std::vector<std::vector<std::vector<double>>>>();
    ASSERT_EQ(matrices.size(), 1030);
    EXPECT_EQ(matrices[1029], (std::vector<std::vector<double>>{{1029, 2058, 3087}, {4116, 5145, 6174}}));
    EXPECT_EQ(H5Easy::load<std::vector<double>>(file, "/Displays/matrix/times").back(), 1029);
    EXPECT_EQ(H5Easy::load<std::vector<int>>(file, "/Displays/bool/values")[1028], 1);
    EXPECT_EQ(H5Easy::load<std::vector<std::string>>(file, "/Displays/text/values")[1029], "1029");
    EXPECT_EQ(H5Easy::load<std::vector<std::complex<double>>>(file, "/Displays/complex/values")[1029], std::complex<double>(1029, -1029));
}

TEST_F(SimulationOutputTest, FinishSaving)
{
    SimulationOutput output(false, true, this->path);
    output.InsertFullySupportedValue("Displays", "x", 0.5, 0.0);
    output.FinishSaving();
    output.FinishSaving();
    H5Easy::File file(this->path, H5Easy::File::ReadOnly);
    EXPECT_EQ(H5Easy::load<std::vector<double>>(file, "/Displays/x/values"), (std::vector<double>{0.5}));
}

TEST_F(SimulationOutputTest, SavingFails)
{
    SimulationOutput output(false, true, this->path);
    // The rows of a data set must have the same size
    output.InsertFullySupportedValue("Displays", "matrix", DoubleMatrix(DoubleMatrix::Zero(2, 2)), 0.0);
    for (int i = 1; i < 5000; i++)
    {
        output.InsertFullySupportedValue("Displays", "matrix", DoubleMatrix(DoubleMatrix::Zero(3, 3)), i);
    }
    EXPECT_THROW(output.FinishSaving(), std::runtime_error);
}
