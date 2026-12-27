#include "BasicOdeSolver.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <spdlog/spdlog.h>
#include <stdexcept>

namespace PySysLinkBase
{
    BasicOdeSolver::BasicOdeSolver(std::shared_ptr<IOdeStepSolver> odeStepSolver, std::shared_ptr<SimulationModel> simulationModel, 
                                    std::vector<std::shared_ptr<ISimulationBlock>> simulationBlocks, std::shared_ptr<SampleTime> sampleTime, 
                                    std::shared_ptr<SimulationOptions> simulationOptions,
                                    double firstTimeStep, bool activateEvents, double eventTolerance, double maximumTimeStep) 
                                    : odeStepSolver(odeStepSolver), simulationModel(simulationModel), simulationBlocks(simulationBlocks), sampleTime(sampleTime), firstTimeStep(firstTimeStep),
                                    activateEvents(activateEvents), eventTolerance(eventTolerance), maximumTimeStep(maximumTimeStep)
    {
        this->continuousStatesInEachBlock = {};
        this->totalStates = 0;
        this->nextUnknownTimeHit = std::numeric_limits<double>::quiet_NaN();
        this->nextSuggestedTimeStep = std::numeric_limits<double>::quiet_NaN();

        for (auto& block : this->simulationBlocks)
        {
            std::shared_ptr<ISimulationBlockWithContinuousStates> blockWithContinuousStates = std::dynamic_pointer_cast<ISimulationBlockWithContinuousStates>(block);
            if (std::dynamic_pointer_cast<ISimulationBlockWithContinuousStates>(block))
            {
                this->continuousStatesInEachBlock.push_back(blockWithContinuousStates->GetContinuousStates().size());
                this->totalStates += blockWithContinuousStates->GetContinuousStates().size();
            }
            else
            {
                this->continuousStatesInEachBlock.push_back(0);
            }

            std::vector<double> knownEvents_i = block->GetKnownEvents(block->GetSampleTime(), simulationOptions->startTime, simulationOptions->stopTime);
            for (const auto& event : knownEvents_i)
            {
                this->knownTimeHits.push_back(event);
            }
        }

        if (simulationOptions->stopTime > simulationOptions->startTime)
        {
            this->knownTimeHits.push_back(simulationOptions->stopTime);
        }

        this->startTime = simulationOptions->startTime;
        this->SortKnownTimeHits();

        this->nextTimeHitStates = {};
    }

    void BasicOdeSolver::SortKnownTimeHits()
    {
        std::sort(this->knownTimeHits.begin(), this->knownTimeHits.end());
        this->knownTimeHits.erase(std::unique(this->knownTimeHits.begin(), this->knownTimeHits.end(), AreTimesEqual), this->knownTimeHits.end());
        this->currentKnownTimeHit = std::lower_bound(this->knownTimeHits.begin(), this->knownTimeHits.end(), this->startTime) - this->knownTimeHits.begin();
    }

    void BasicOdeSolver::AddKnownTimeHits(const std::vector<double>& timeHits)
    {
        this->knownTimeHits.insert(this->knownTimeHits.end(), timeHits.begin(), timeHits.end());
        this->SortKnownTimeHits();
    }

    void BasicOdeSolver::AlignKnownTimeHits(const std::vector<double>& sortedTimeHits)
    {
        for (double& knownTimeHit : this->knownTimeHits)
        {
            auto next = std::lower_bound(sortedTimeHits.begin(), sortedTimeHits.end(), knownTimeHit);
            if (next != sortedTimeHits.end() && AreTimesEqual(*next, knownTimeHit))
            {
                knownTimeHit = *next;
            }
            else if (next != sortedTimeHits.begin() && AreTimesEqual(*std::prev(next), knownTimeHit))
            {
                knownTimeHit = *std::prev(next);
            }
        }
        this->SortKnownTimeHits();
    }

    void BasicOdeSolver::ComputeMinorOutputs(std::shared_ptr<SampleTime> sampleTime, double currentTime)
    {
        for (auto& block : this->simulationBlocks)
        {
            this->ComputeBlockOutputs(block, sampleTime, currentTime, true);
        }
    }

    std::vector<double> BasicOdeSolver::GetStates()
    {
        std::vector<double> states(this->totalStates, 0.0);

        int i = 0;
        int currentIndex = 0;
        for (auto& block : this->simulationBlocks)
        {
            std::shared_ptr<ISimulationBlockWithContinuousStates> blockWithContinuousStates = std::dynamic_pointer_cast<ISimulationBlockWithContinuousStates>(block);
            if (blockWithContinuousStates)
            {
                std::vector<double> states_i = blockWithContinuousStates->GetContinuousStates();
                for (int j = 0; j < states_i.size(); j++)
                {
                    states[currentIndex] = states_i[j];
                    currentIndex++;
                }
            }

            i += 1;
        }
        
        return states;
    }

    std::vector<double> BasicOdeSolver::GetDerivatives(std::shared_ptr<SampleTime> sampleTime, double currentTime)
    {
        std::vector<double> derivatives(this->totalStates, 0.0);

        int i = 0;
        int currentIndex = 0;
        for (auto& block : this->simulationBlocks)
        {
            std::shared_ptr<ISimulationBlockWithContinuousStates> blockWithContinuousStates = std::dynamic_pointer_cast<ISimulationBlockWithContinuousStates>(block);
            if (blockWithContinuousStates)
            {
                std::vector<double> derivatives_i = blockWithContinuousStates->GetContinuousStateDerivatives(sampleTime, currentTime);
                for (int j = 0; j < derivatives_i.size(); j++)
                {
                    derivatives[currentIndex] = derivatives_i[j];
                    currentIndex++;
                }
            }

            i += 1;
        }

        return derivatives;
    }



    std::vector<std::vector<double>> BasicOdeSolver::GetJacobian(std::shared_ptr<SampleTime> sampleTime, double currentTime)
    {
        std::vector<std::vector<double>> jacobian(this->totalStates, std::vector<double>(this->totalStates, 0.0));

        std::vector<double> originalDerivatives = this->GetDerivatives(sampleTime, currentTime);
        std::vector<double> originalStates = this->GetStates();


        for (int i = 0; i < this->totalStates; i++)
        {
            std::vector<double> states = originalStates;
            // Small, so that a nonlinear system is a line in between and the corners of the blocks are not crossed, but far
            // above the rounding of the derivatives
            const double insertedPerturbation = std::max(1e-7 * std::abs(states[i]), 1e-9);
            states[i] += insertedPerturbation;

            this->SetStates(states);
            this->ComputeMinorOutputs(sampleTime, currentTime);
            std::vector<double> derivativesPerturbed = this->GetDerivatives(sampleTime, currentTime);

            for (int j = 0; j < this->totalStates; j++)
            {
                jacobian[j][i] = (derivativesPerturbed[j] - originalDerivatives[j]) / insertedPerturbation;
            }
        }
        this->SetStates(originalStates);
        return jacobian;
    }

    const std::vector<std::pair<double, double>> BasicOdeSolver::GetEvents(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double eventTime, std::vector<double> eventTimeStates) const
    {
        spdlog::get("default_pysyslink")->debug("Looking for events...");
        std::vector<std::pair<double, double>> events = {};

        int currentIndex = 0;
        int i = 0;
        for (auto& block : this->simulationBlocks)
        {
            std::vector<double>::const_iterator first = eventTimeStates.begin() + currentIndex;
            std::vector<double>::const_iterator last = eventTimeStates.begin() + currentIndex + this->continuousStatesInEachBlock[i];
            std::vector<double> eventTimeStates_i(first, last);
            std::vector<std::pair<double, double>> events_i = block->GetEvents(sampleTime, eventTime, eventTimeStates_i);
            for (int j = 0; j < events_i.size(); j++)
            {
                events.push_back(events_i[j]);
            }
            currentIndex += this->continuousStatesInEachBlock[i];

            i += 1;
        }
        return events;
    }

    std::vector<std::pair<double, double>> BasicOdeSolver::EvaluateEvents(const std::vector<double>& states, double time)
    {
        // Blocks without states only see the candidate states through their inputs
        this->SetStates(states);
        this->ComputeMinorOutputs(this->sampleTime, time);
        return this->GetEvents(this->sampleTime, time, states);
    }

    bool BasicOdeSolver::HasSignChange(const std::vector<std::pair<double, double>>& initialEvents, const std::vector<std::pair<double, double>>& currentEvents)
    {
        if (initialEvents.size() != currentEvents.size())
        {
            throw std::runtime_error("The number of events changed during a step, from " + std::to_string(initialEvents.size()) + " to " + std::to_string(currentEvents.size()));
        }
        for (std::size_t i = 0; i < currentEvents.size(); i++)
        {
            if ((initialEvents[i].first < 0) != (currentEvents[i].first < 0))
            {
                return true;
            }
        }
        return false;
    }

    void BasicOdeSolver::SetStates(std::vector<double> newStates)
    {
        int currentIndex = 0;
        int i = 0;
        for (auto& block : this->simulationBlocks)
        {
            std::shared_ptr<ISimulationBlockWithContinuousStates> blockWithContinuousStates = std::dynamic_pointer_cast<ISimulationBlockWithContinuousStates>(block);
            if (blockWithContinuousStates)
            {
                std::vector<double>::const_iterator first = newStates.begin() + currentIndex;
                std::vector<double>::const_iterator last = newStates.begin() + currentIndex + this->continuousStatesInEachBlock[i];
                std::vector<double> newStates_i(first, last);
                blockWithContinuousStates->SetContinuousStates(newStates_i);

                currentIndex += this->continuousStatesInEachBlock[i];
            }

            i += 1;
        }
    }


    void BasicOdeSolver::ComputeBlockOutputs(std::shared_ptr<ISimulationBlock> block, std::shared_ptr<SampleTime> sampleTime, double currentTime, bool isMinorStep)
    {
        block->ComputeOutputsOfBlock(sampleTime, currentTime, isMinorStep);
        this->simulationModel->PropagateOutputs(block);
    }

    std::vector<double> BasicOdeSolver::SystemModel(std::vector<double> states, double time)
    {
        this->SetStates(states);
        this->ComputeMinorOutputs(this->sampleTime, time);
        return this->GetDerivatives(this->sampleTime, time);
    }
    
    std::vector<std::vector<double>> BasicOdeSolver::SystemModelJacobian(std::vector<double> states, double time)
    {
        this->SetStates(states);
        this->ComputeMinorOutputs(this->sampleTime, time);
        return this->GetJacobian(this->sampleTime, time);
    }

    void BasicOdeSolver::UpdateStatesToNextTimeHits()
    {
        if (this->nextTimeHitStates.size() != 0)
        {
            this->SetStates(this->nextTimeHitStates);
        }
    }

    std::tuple<bool, std::vector<double>, double> BasicOdeSolver::OdeStepSolverStep(std::function<std::vector<double>(std::vector<double>, double)> systemLambda, 
                                            std::function<std::vector<std::vector<double>>(std::vector<double>, double)> systemJacobianLambda,
                                            std::vector<double> states_0, double currentTime, double timeStep)
    {
        if (this->totalStates == 0)
        {
            // Nothing to integrate, so there is no error to limit the step. It grows as fast as with the other solvers.
            return {true, {}, 5 * timeStep};
        }

        std::tuple<bool, std::vector<double>, double> result;
        if (this->odeStepSolver->IsJacobianNeeded())
        {
            spdlog::get("default_pysyslink")->debug("Jacobian needed");
            result = this->odeStepSolver->SolveStep(systemLambda, systemJacobianLambda, states_0, currentTime, timeStep);
        }
        else
        {
            spdlog::get("default_pysyslink")->debug("Jacobian not needed");
            result = this->odeStepSolver->SolveStep(systemLambda, states_0, currentTime, timeStep);
        }
        return result;
    }


    void BasicOdeSolver::DoStep(double currentTime, double timeStep)
    {
        auto systemLambda = [this](std::vector<double> states, double time) {
            return this->SystemModel(states, time);
        };

        auto systemJacobianLambda = [this](std::vector<double> states, double time) {
            return this->SystemModelJacobian(states, time);
        };

        timeStep = std::min(timeStep, this->maximumTimeStep);
        const double requestedTimeStep = timeStep;

        spdlog::get("default_pysyslink")->debug("Requested step size in time {}: {}", currentTime, timeStep);

        if (this->currentKnownTimeHit < this->knownTimeHits.size())
        {
            if (currentTime == this->knownTimeHits[this->currentKnownTimeHit])
            {
                this->currentKnownTimeHit += 1;
            }
            else if (currentTime > this->knownTimeHits[this->currentKnownTimeHit])
            {
                throw std::runtime_error("Current time is " + std::to_string(currentTime) + " but a known time hit should have already been resolved: " + std::to_string(this->knownTimeHits[this->currentKnownTimeHit]));
            }
            if (this->currentKnownTimeHit < this->knownTimeHits.size() && (currentTime + timeStep) > this->knownTimeHits[this->currentKnownTimeHit])
            {
                timeStep = this->knownTimeHits[this->currentKnownTimeHit] - currentTime;
                spdlog::get("default_pysyslink")->debug("A step size was requested, but a known time hit had to be solved before. New proposed time step: {}", timeStep);
            }
        }
        else {
            spdlog::get("default_pysyslink")->debug("Looks like last iteration");
        }

        const std::vector<double> initialStates = this->GetStates();

        auto tryStep = [&](double step) {
            return this->OdeStepSolverStep(systemLambda, systemJacobianLambda, initialStates, currentTime, step);
        };

        // Reduces the step until the solver accepts it. Updates the step to the accepted one.
        auto stepUntilAccepted = [&](double& step) {
            auto result = tryStep(step);
            while (!std::get<0>(result))
            {
                spdlog::get("default_pysyslink")->debug("Step with size: {} rejected, trying new suggested step size; {}", step, std::get<2>(result));
                step = std::get<2>(result);
                result = tryStep(step);
            }
            return result;
        };

        std::vector<std::pair<double, double>> initialEvents = {};
        if (this->activateEvents)
        {
            initialEvents = this->EvaluateEvents(initialStates, currentTime);
        }

        double appliedTimeStep = timeStep;
        auto result = stepUntilAccepted(appliedTimeStep);
        double newSuggestedTimeStep = std::get<2>(result);

        if (!initialEvents.empty())
        {
            while (this->HasSignChange(initialEvents, this->EvaluateEvents(std::get<1>(result), currentTime + appliedTimeStep)))
            {
                // Bisection. There is no event until t_1, and there is one until t_2, whose step is in result.
                double t_1 = currentTime;
                double t_2 = currentTime + appliedTimeStep;
                spdlog::get("default_pysyslink")->debug("Event happened on interval {} - {}", t_1, t_2);

                bool isStepRejected = false;
                double rejectedSuggestedTimeStep = 0.0;
                while ((t_2 - t_1) > this->eventTolerance)
                {
                    const double center = t_1 + (t_2 - t_1) / 2;
                    if (center <= t_1 || center >= t_2)
                    {
                        break; // The tolerance is below the resolution of the time
                    }

                    auto centerResult = tryStep(center - currentTime);
                    if (!std::get<0>(centerResult))
                    {
                        isStepRejected = true;
                        rejectedSuggestedTimeStep = std::get<2>(centerResult);
                        break;
                    }

                    if (this->HasSignChange(initialEvents, this->EvaluateEvents(std::get<1>(centerResult), center)))
                    {
                        t_2 = center;
                        result = centerResult;
                    }
                    else
                    {
                        t_1 = center;
                    }
                }

                if (!isStepRejected)
                {
                    spdlog::get("default_pysyslink")->debug("Event resolved, new time hit: {}", t_2);
                    // The step was shortened by the event, not by the solver, so the next one can be as long as the original
                    newSuggestedTimeStep = std::max(std::get<2>(result), appliedTimeStep);
                    appliedTimeStep = t_2 - currentTime;
                    break;
                }

                // A rejected step has no valid states. Start again with the smaller step that the solver suggests.
                appliedTimeStep = rejectedSuggestedTimeStep;
                result = stepUntilAccepted(appliedTimeStep);
                newSuggestedTimeStep = std::get<2>(result);
            }
        }

        // Leave the blocks as they are at the start of the step, the outputs for that time are computed after this
        this->SetStates(initialStates);
        this->ComputeMinorOutputs(this->sampleTime, currentTime);

        this->nextTimeHitStates = std::get<1>(result);
        spdlog::get("default_pysyslink")->debug("Applied step size in time {}: {}", currentTime, appliedTimeStep);

        if (appliedTimeStep == timeStep && timeStep < requestedTimeStep)
        {
            // The step was shortened by a known time hit, so the next one can be as long as the requested one
            newSuggestedTimeStep = std::max(newSuggestedTimeStep, requestedTimeStep);
        }
        this->nextSuggestedTimeStep = newSuggestedTimeStep;
        this->nextUnknownTimeHit = currentTime + appliedTimeStep;
        if (this->currentKnownTimeHit < this->knownTimeHits.size() && AreTimesEqual(this->nextUnknownTimeHit, this->knownTimeHits[this->currentKnownTimeHit]))
        {
            this->nextUnknownTimeHit = this->knownTimeHits[this->currentKnownTimeHit];
        }
    }

    double BasicOdeSolver::GetNextTimeHit() const
    {
        if (this->currentKnownTimeHit < this->knownTimeHits.size())
        {
            return std::min(this->nextUnknownTimeHit, this->knownTimeHits[this->currentKnownTimeHit]);
        }
        else
        {
            return this->nextUnknownTimeHit;
        }
    }

    double BasicOdeSolver::GetNextSuggestedTimeStep() const
    {
        return this->nextSuggestedTimeStep;
    }
} // namespace PySysLinkBase
