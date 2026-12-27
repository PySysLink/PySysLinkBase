#include "SimulationOutput.h"
#include <highfive/H5File.hpp>
#include <highfive/H5DataSet.hpp>
#include <highfive/H5DataSpace.hpp>
#include "Logging.h"
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <variant>
#include <complex>

namespace PySysLinkBase
{
    namespace
    {
        constexpr std::size_t SAMPLES_IN_CHUNK = 1024;

        // Adds samples at the end of a dataset, which is created with the first ones. The first dimension is the sample,
        // and the others are the ones of each of them.
        template <typename T>
        void AppendToDataSet(HighFive::File& file, const std::string& path, const std::vector<T>& values, std::size_t samples, const std::vector<std::size_t>& sampleDimensions)
        {
            auto withSamples = [&](std::size_t firstDimension) {
                std::vector<std::size_t> dimensions = {firstDimension};
                dimensions.insert(dimensions.end(), sampleDimensions.begin(), sampleDimensions.end());
                return dimensions;
            };

            if (!file.exist(path))
            {
                HighFive::DataSetCreateProps properties;
                const std::vector<std::size_t> chunk = withSamples(SAMPLES_IN_CHUNK);
                properties.add(HighFive::Chunking(std::vector<hsize_t>(chunk.begin(), chunk.end())));
                file.createDataSet<T>(path, HighFive::DataSpace(withSamples(0), withSamples(HighFive::DataSpace::UNLIMITED)), properties);
            }

            HighFive::DataSet dataSet = file.getDataSet(path);
            const std::size_t previousSamples = dataSet.getDimensions()[0];
            if (dataSet.getDimensions() != withSamples(previousSamples))
            {
                throw std::runtime_error("Matrix dimensions changed for signal '" + path + "'");
            }
            dataSet.resize(withSamples(previousSamples + samples));
            std::vector<std::size_t> offset(sampleDimensions.size() + 1, 0);
            offset[0] = previousSamples;
            auto selection = dataSet.select(offset, withSamples(samples));
            if (sampleDimensions.empty())
            {
                selection.write(values);
            }
            else
            {
                selection.write_raw(values.data());
            }
        }

        template <typename T>
        void AppendValues(HighFive::File& file, const std::string& path, const std::vector<FullySupportedSignalValue>& values)
        {
            // The booleans are saved as integers
            if constexpr (std::is_same_v<T, IntMatrix> || std::is_same_v<T, DoubleMatrix> || std::is_same_v<T, BoolMatrix> || std::is_same_v<T, ComplexMatrix>)
            {
                using Element = std::conditional_t<std::is_same_v<T, BoolMatrix>, int, typename T::Scalar>;
                const auto& first = std::get<T>(values.front());
                std::vector<Element> elements;
                for (const auto& value : values)
                {
                    const auto& matrix = std::get<T>(value);
                    if (matrix.rows() != first.rows() || matrix.cols() != first.cols())
                    {
                        throw std::runtime_error("Matrix dimensions changed for signal '" + path + "'");
                    }
                    for (Eigen::Index row = 0; row < matrix.rows(); ++row)
                    {
                        for (Eigen::Index column = 0; column < matrix.cols(); ++column)
                        {
                            elements.push_back(matrix(row, column));
                        }
                    }
                }
                AppendToDataSet(file, path, elements, values.size(), {static_cast<std::size_t>(first.rows()), static_cast<std::size_t>(first.cols())});
            }
            else
            {
                std::vector<std::conditional_t<std::is_same_v<T, bool>, int, T>> elements;
                for (const auto& value : values)
                {
                    elements.push_back(std::get<T>(value));
                }
                AppendToDataSet(file, path, elements, values.size(), {});
            }
        }

        void AppendTask(HighFive::File& file, const WriteTask& task)
        {
            std::visit([&](const auto& firstValue) {
                AppendValues<std::decay_t<decltype(firstValue)>>(file, task.datasetPath + "/values", task.values);
            }, task.values.front());
            AppendToDataSet(file, task.datasetPath + "/times", task.times, task.times.size(), {});
        }
    }

    SimulationOutput::SimulationOutput(bool saveToVectors, bool saveToFileContinuously, std::string hdf5FileName)
        : saveToVectors(saveToVectors),
        saveToFileContinuously(saveToFileContinuously),
        hdf5FileName(std::move(hdf5FileName))
    {
        if (this->saveToFileContinuously)
        {
            auto file = std::make_shared<HighFive::File>(this->hdf5FileName, HighFive::File::Overwrite);
            this->ioThread = std::thread([this, file]{
                for (WriteTask task; this->taskQueue.pop(task);)
                {
                    if (!this->savingError.empty())
                    {
                        continue;
                    }
                    try
                    {
                        AppendTask(*file, task);
                    }
                    catch (const std::exception& error)
                    {
                        this->savingError = "Could not save the signals to " + this->hdf5FileName + ": " + error.what();
                        PSL_LOG_WARN("engine/output", "{}. The simulation continues without saving them.", this->savingError);
                    }
                }
                file->flush();
            });
        }
    }

    SimulationOutput::~SimulationOutput()
    {
        this->StopSaving();
    }

    void SimulationOutput::FinishSaving()
    {
        this->StopSaving();
        if (!this->savingError.empty())
        {
            throw std::runtime_error(this->savingError);
        }
    }

    void SimulationOutput::StopSaving()
    {
        if (this->ioThread.joinable())
        {
            for (auto& [path, task] : this->writeTasks)
            {
                if (!task.values.empty())
                {
                    this->taskQueue.push(std::move(task));
                }
            }
            this->taskQueue.shutdown();
            this->ioThread.join();
        }
    }

    void SimulationOutput::InsertUnknownValue(
        const std::string& signalType,
        const std::string& signalId,
        const std::shared_ptr<PySysLinkBase::UnknownTypeSignalValue>& value,
        double currentTime)
    {
        FullySupportedSignalValue fullySupportedValue = ConvertToFullySupportedSignalValue(value);
        this->InsertFullySupportedValue(signalType, signalId, fullySupportedValue, currentTime);
    }

    void SimulationOutput::InsertFullySupportedValue(
        const std::string& signalType,
        const std::string& signalId,
        const FullySupportedSignalValue& value,
        double currentTime)
    {
        if (this->saveToFileContinuously)
        {
            const std::string path = "/" + signalType + "/" + signalId;
            WriteTask& task = this->writeTasks[path];
            task.datasetPath = path;
            task.times.push_back(currentTime);
            task.values.push_back(value);
            if (task.values.size() >= SAMPLES_IN_CHUNK)
            {
                this->taskQueue.push(std::move(task));
                task = WriteTask();
            }
        }
        if (!this->saveToVectors)
        {
            return;
        }

        std::visit(
            [&](auto&& arg) {
                using T = std::decay_t<decltype(arg)>;
                this->InsertValueTyped<T>(signalType, signalId, arg, currentTime);
            },
            value);
    }

    void SimulationOutput::WriteJson(const std::string& filename) const
    {
        std::ofstream out(filename);
        if (!out)
        {
            throw std::runtime_error("Could not write the output file: " + filename);
        }

        out << "{";

        bool firstType = true;

        for (const auto& [signalType, innerMap] : signals)
        {
            if (!firstType)
                out << ",";

            firstType = false;

            out << "\n  \"" << escapeJson(signalType) << "\": {";

            bool firstSignal = true;

            for (const auto& [signalId, signal] : innerMap)
            {
                if (!firstSignal)
                    out << ",";

                firstSignal = false;

                out << "\n    \"" << escapeJson(signalId) << "\": {";

                //------------------------------------------------------
                // Times
                //------------------------------------------------------

                out << "\n      \"times\": [";

                for (size_t i = 0; i < signal->times.size(); ++i)
                {
                    if (i)
                        out << ",";

                    WriteJsonValue(out, signal->times[i]);
                }

                out << "],";

                //------------------------------------------------------
                // Values
                //------------------------------------------------------

                out << "\n      \"values\": ";

                signal->WriteValuesJson(out);

                out << "\n    }";
            }

            out << "\n  }";
        }

        out << "\n}\n";
    }
}
