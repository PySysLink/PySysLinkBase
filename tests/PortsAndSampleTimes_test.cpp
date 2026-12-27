#include <gtest/gtest.h>

#include <PySysLinkBase/FullySupportedSignalValue.h>
#include <PySysLinkBase/PortsAndSignalValues/PortTypeMetadata.h>
#include <PySysLinkBase/SampleTime.h>
#include <PySysLinkBase/TimeComparison.h>

#include <limits>

using namespace PySysLinkBase;

TEST(SampleTimeTest, InvalidValuesAreReported)
{
    EXPECT_THROW(SampleTime(SampleTimeType::discrete), std::invalid_argument);
    EXPECT_THROW(SampleTime(SampleTimeType::discrete, 0.0), std::out_of_range);
    EXPECT_THROW(SampleTime(SampleTimeType::discrete, -2.0), std::out_of_range);
    EXPECT_THROW(SampleTime(SampleTimeType::continuous), std::invalid_argument);
    EXPECT_THROW(SampleTime(SampleTimeType::inherited), std::invalid_argument);
    EXPECT_THROW(SampleTime(SampleTimeType::inherited, std::vector<SampleTimeType>{SampleTimeType::inherited}), std::invalid_argument);
}

TEST(SampleTimeTest, OnlyTheValuesOfItsTypeCanBeRead)
{
    const SampleTime discrete(SampleTimeType::discrete, 0.5);
    EXPECT_EQ(discrete.GetDiscreteSampleTime(), 0.5);
    EXPECT_THROW(discrete.GetContinuousSampleTimeGroup(), std::out_of_range);
    const SampleTime continuous(SampleTimeType::continuous, 2);
    EXPECT_EQ(continuous.GetContinuousSampleTimeGroup(), 2);
    EXPECT_THROW(continuous.GetDiscreteSampleTime(), std::out_of_range);
}

TEST(TimeComparisonTest, OnlyIgnoresTheRounding)
{
    EXPECT_TRUE(AreTimesEqual(3 * 0.1, 0.3));
    EXPECT_TRUE(AreTimesEqual(0.0, 0.0));
    EXPECT_FALSE(AreTimesEqual(1.0, 1.0 + 1e-10));
    EXPECT_FALSE(AreTimesEqual(0.0, 1e-15));
}

TEST(PortTypeMetadataTest, Parsing)
{
    const auto types = ParsePortTypeMetadatas({"FullySupportedSignalValue.matrix<double>", "FullySupportedSignalValueType.Any", "Enumeration:Color", "Structure:Point", "PointerToObject:Car"});
    ASSERT_EQ(types.size(), 5);
    EXPECT_EQ(types[0].category, PortCategory::FullySupportedSignalValue);
    EXPECT_EQ(types[0].signalValueType, "matrix<double>");
    EXPECT_EQ(types[1].signalValueType, std::nullopt);
    EXPECT_EQ(types[2].enumerationName, "Color");
    EXPECT_EQ(types[3].structureName, "Point");
    EXPECT_EQ(types[4].pointingObjectClassName, "Car");
    EXPECT_THROW(ParsePortTypeMetadatas({"unknown"}), std::invalid_argument);
}

template <typename T>
void ExpectConversionKeepsTheValue(const T& value)
{
    const auto converted = ConvertToFullySupportedSignalValue(std::make_shared<SignalValue<T>>(value));
    ASSERT_TRUE(std::holds_alternative<T>(converted));
    EXPECT_EQ(std::get<T>(converted), value);
}

TEST(FullySupportedSignalValueTest, Conversion)
{
    ExpectConversionKeepsTheValue(3);
    ExpectConversionKeepsTheValue(2.5);
    ExpectConversionKeepsTheValue(true);
    ExpectConversionKeepsTheValue(std::complex<double>(1, 2));
    ExpectConversionKeepsTheValue(std::string("text"));
    ExpectConversionKeepsTheValue(IntMatrix(IntMatrix::Constant(2, 3, 4)));
    ExpectConversionKeepsTheValue(DoubleMatrix(DoubleMatrix::Constant(1, 2, 0.5)));
    ExpectConversionKeepsTheValue(BoolMatrix(BoolMatrix::Constant(1, 1, true)));
    ExpectConversionKeepsTheValue(ComplexMatrix(ComplexMatrix::Constant(1, 1, {0, 1})));
    EXPECT_THROW(ConvertToFullySupportedSignalValue(std::make_shared<SignalValue<float>>(1.0f)), std::runtime_error);
}
