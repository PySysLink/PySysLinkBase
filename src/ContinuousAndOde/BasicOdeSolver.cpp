#include "BasicOdeSolver.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include "../Logging.h"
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
        this->startTime = simulationOptions->startTime;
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

            const double startTime = simulationOptions->startTime;
            std::vector<double> knownEvents_i = block->RunOperation(startTime, [&] { return block->GetKnownEvents(block->GetSampleTime(), startTime, simulationOptions->stopTime); });
            for (const auto& event : knownEvents_i)
            {
                this->knownTimeHits.push_back(event);
            }
            const std::vector<PeriodicEvent> periodicEvents_i = block->RunOperation(startTime, [&] { return block->GetPeriodicKnownEvents(block->GetSampleTime(), startTime); });
            for (const auto& event : periodicEvents_i)
            {
                this->AddPeriodicEvent(event, *block);
            }
        }

        if (simulationOptions->stopTime > simulationOptions->startTime)
        {
            this->knownTimeHits.push_back(simulationOptions->stopTime);
        }

        this->SortKnownTimeHits();

        this->nextTimeHitStates = {};
    }

    void BasicOdeSolver::SortKnownTimeHits()
    {
        std::sort(this->knownTimeHits.begin(), this->knownTimeHits.end());
        this->knownTimeHits.erase(std::unique(this->knownTimeHits.begin(), this->knownTimeHits.end(), AreTimesEqual), this->knownTimeHits.end());
        this->currentKnownTimeHit = std::lower_bound(this->knownTimeHits.begin(), this->knownTimeHits.end(), this->startTime) - this->knownTimeHits.begin();
    }

    void BasicOdeSolver::AlignKnownTimeHits(const std::function<double(double)>& alignTime)
    {
        this->alignTime = alignTime;
        std::transform(this->knownTimeHits.begin(), this->knownTimeHits.end(), this->knownTimeHits.begin(), alignTime);
        this->SortKnownTimeHits();
        for (PeriodicTimeHit& timeHit : this->periodicTimeHits)
        {
            timeHit.time = alignTime(timeHit.time);
        }
        std::make_heap(this->periodicTimeHits.begin(), this->periodicTimeHits.end(), IsLater);
    }

    void BasicOdeSolver::AddPeriodicEvent(const PeriodicEvent& event, const ISimulationBlock& block)
    {
        if (!(event.period > 0) || !std::isfinite(event.period) || !std::isfinite(event.offset))
        {
            throw std::invalid_argument("Block " + block.GetDescription() + " has a periodic event with period " + std::to_string(event.period) + " and offset "
                + std::to_string(event.offset) + ". The period must be greater than 0, and both must be finite.");
        }
        const std::int64_t number = static_cast<std::int64_t>(std::max(0.0, std::ceil((this->startTime - event.offset) / event.period)));
        this->periodicTimeHits.push_back({event, number, event.offset + number * event.period});
        std::push_heap(this->periodicTimeHits.begin(), this->periodicTimeHits.end(), IsLater);
    }

    void BasicOdeSolver::PassKnownTimeHits(double currentTime)
    {
        // Several known time hits can be the current time with different rounding
        auto isPassed = [currentTime](double timeHit) {
            const bool isCurrentTime = AreTimesEqual(timeHit, currentTime);
            if (timeHit < currentTime && !isCurrentTime)
            {
                throw std::runtime_error("Current time is " + std::to_string(currentTime) + " but a known time hit should have already been resolved: " + std::to_string(timeHit));
            }
            return isCurrentTime;
        };

        while (this->currentKnownTimeHit < this->knownTimeHits.size() && isPassed(this->knownTimeHits[this->currentKnownTimeHit]))
        {
            this->currentKnownTimeHit += 1;
        }
        while (!this->periodicTimeHits.empty() && isPassed(this->periodicTimeHits.front().time))
        {
            std::pop_heap(this->periodicTimeHits.begin(), this->periodicTimeHits.end(), IsLater);
            PeriodicTimeHit& timeHit = this->periodicTimeHits.back();
            timeHit.number += 1;
            timeHit.time = this->alignTime(timeHit.event.offset + timeHit.number * timeHit.event.period);
            std::push_heap(this->periodicTimeHits.begin(), this->periodicTimeHits.end(), IsLater);
        }
    }

    double BasicOdeSolver::GetNextKnownTimeHit() const
    {
        double nextTimeHit = std::numeric_limits<double>::infinity();
        if (this->currentKnownTimeHit < this->knownTimeHits.size())
        {
            nextTimeHit = this->knownTimeHits[this->currentKnownTimeHit];
        }
        if (!this->periodicTimeHits.empty())
        {
            nextTimeHit = std::min(nextTimeHit, this->periodicTimeHits.front().time);
        }
        return nextTimeHit;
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
                std::vector<double> derivatives_i = block->RunOperation(currentTime, [&] { return blockWithContinuousStates->GetContinuousStateDerivatives(sampleTime, currentTime); });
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
        PSL_LOG_DEBUG("engine/events", "Looking for events...");
        std::vector<std::pair<double, double>> events = {};

        int currentIndex = 0;
        int i = 0;
        for (auto& block : this->simulationBlocks)
        {
            std::vector<double>::const_iterator first = eventTimeStates.begin() + currentIndex;
            std::vector<double>::const_iterator last = eventTimeStates.begin() + currentIndex + this->continuousStatesInEachBlock[i];
            std::vector<double> eventTimeStates_i(first, last);
            std::vector<std::pair<double, double>> events_i = block->RunOperation(eventTime, [&] { return block->GetEvents(sampleTime, eventTime, eventTimeStates_i); });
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
            PSL_LOG_DEBUG("engine/solver", "Jacobian needed");
            result = this->odeStepSolver->SolveStep(systemLambda, systemJacobianLambda, states_0, currentTime, timeStep);
        }
        else
        {
            PSL_LOG_DEBUG("engine/solver", "Jacobian not needed");
            result = this->odeStepSolver->SolveStep(systemLambda, states_0, currentTime, timeStep);
        }
        return result;
    }


    void BasicOdeSolver::DoStep(double currentTime, double timeStep, double nextDiscreteTimeHit)
    {
        auto systemLambda = [this](std::vector<double> states, double time) {
            return this->SystemModel(states, time);
        };

        auto systemJacobianLambda = [this](std::vector<double> states, double time) {
            return this->SystemModelJacobian(states, time);
        };

        timeStep = std::min(timeStep, this->maximumTimeStep);
        const double requestedTimeStep = timeStep;

        PSL_LOG_DEBUG("engine/solver", "Requested step size in time {}: {}", currentTime, timeStep);

        this->PassKnownTimeHits(currentTime);
        const double nextKnownTimeHit = std::min(nextDiscreteTimeHit, this->GetNextKnownTimeHit());
        if ((currentTime + timeStep) > nextKnownTimeHit)
        {
            timeStep = nextKnownTimeHit - currentTime;
            PSL_LOG_DEBUG("engine/solver", "A step size was requested, but a known time hit had to be solved before. New proposed time step: {}", timeStep);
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
                PSL_LOG_DEBUG("engine/solver", "Step with size: {} rejected, trying new suggested step size; {}", step, std::get<2>(result));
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
                PSL_LOG_DEBUG("engine/events", "Event happened on interval {} - {}", t_1, t_2);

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
                    PSL_LOG_DEBUG("engine/events", "Event resolved, new time hit: {}", t_2);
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
        PSL_LOG_DEBUG("engine/solver", "Applied step size in time {}: {}", currentTime, appliedTimeStep);

        if (appliedTimeStep == timeStep && timeStep < requestedTimeStep)
        {
            // The step was shortened by a known time hit, so the next one can be as long as the requested one
            newSuggestedTimeStep = std::max(newSuggestedTimeStep, requestedTimeStep);
        }
        this->nextSuggestedTimeStep = newSuggestedTimeStep;
        this->nextUnknownTimeHit = currentTime + appliedTimeStep;
        if (std::isfinite(nextKnownTimeHit) && AreTimesEqual(this->nextUnknownTimeHit, nextKnownTimeHit))
        {
            this->nextUnknownTimeHit = nextKnownTimeHit;
        }
    }

    double BasicOdeSolver::GetNextTimeHit() const
    {
        return std::min(this->nextUnknownTimeHit, this->GetNextKnownTimeHit());
    }

    double BasicOdeSolver::GetNextSuggestedTimeStep() const
    {
        return this->nextSuggestedTimeStep;
    }
} // namespace PySysLinkBase
