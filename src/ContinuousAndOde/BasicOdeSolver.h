#ifndef SRC_BASIC_ODE_SOLVER
#define SRC_BASIC_ODE_SOLVER

#include "IOdeStepSolver.h"
#include "ISimulationBlockWithContinuousStates.h"
#include "../SimulationModel.h"
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <vector>
#include "../SimulationOptions.h"
#include "../TimeComparison.h"

namespace PySysLinkBase
{

    class BasicOdeSolver
    {
        private:
            std::shared_ptr<IOdeStepSolver> odeStepSolver;
            std::shared_ptr<SimulationModel> simulationModel;
            std::vector<std::shared_ptr<ISimulationBlock>> simulationBlocks;
            std::vector<int> continuousStatesInEachBlock;
            int totalStates;

            std::vector<double> knownTimeHits = {};
            std::size_t currentKnownTimeHit = 0;
            double startTime;
            void SortKnownTimeHits();

            // The next time hit of a periodic event, computed from the number of the event to not accumulate the rounding
            struct PeriodicTimeHit
            {
                PeriodicEvent event;
                std::int64_t number;
                double time;
            };
            std::vector<PeriodicTimeHit> periodicTimeHits = {}; // Heap with the earliest one at the front
            static bool IsLater(const PeriodicTimeHit& timeHit1, const PeriodicTimeHit& timeHit2) { return timeHit1.time > timeHit2.time; }
            void AddPeriodicEvent(const PeriodicEvent& event, const ISimulationBlock& block);
            std::function<double(double)> alignTime = [](double time) { return time; };

            // Leaves the known time hits after currentTime as the next ones
            void PassKnownTimeHits(double currentTime);
            double GetNextKnownTimeHit() const; // Infinity when there are no more
            double nextUnknownTimeHit;
            double nextSuggestedTimeStep;
            std::vector<double> nextTimeHitStates;

            std::shared_ptr<SampleTime> sampleTime;
            
            void ComputeBlockOutputs(std::shared_ptr<ISimulationBlock> block, std::shared_ptr<SampleTime> sampleTime, double currentTime, bool isMinorStep=false);
            void ComputeMinorOutputs(std::shared_ptr<SampleTime> sampleTime, double currentTime);
            std::vector<double> GetDerivatives(std::shared_ptr<SampleTime> sampleTime, double currentTime);
            std::vector<std::vector<double>> GetJacobian(std::shared_ptr<SampleTime> sampleTime, double currentTime);
            void SetStates(std::vector<double> newStates);
            std::vector<double> GetStates();

            std::tuple<bool, std::vector<double>, double> OdeStepSolverStep(std::function<std::vector<double>(std::vector<double>, double)> systemLambda, 
                                                    std::function<std::vector<std::vector<double>>(std::vector<double>, double)> systemJacobianLambda,
                                                    std::vector<double> states_0, double currentTime, double timeStep);

            bool activateEvents;
            double eventTolerance;
            double maximumTimeStep;
            const std::vector<std::pair<double, double>> GetEvents(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double eventTime, std::vector<double> eventTimeStates) const;

            // Event values of the blocks for some candidate states. Leaves the blocks with those states.
            std::vector<std::pair<double, double>> EvaluateEvents(const std::vector<double>& states, double time);
            static bool HasSignChange(const std::vector<std::pair<double, double>>& initialEvents, const std::vector<std::pair<double, double>>& currentEvents);
        public:
            double firstTimeStep;

            std::vector<double> SystemModel(std::vector<double> states, double time);
            std::vector<std::vector<double>> SystemModelJacobian(std::vector<double> states, double time);

            BasicOdeSolver(std::shared_ptr<IOdeStepSolver> odeStepSolver, std::shared_ptr<SimulationModel> simulationModel, 
                            std::vector<std::shared_ptr<ISimulationBlock>> simulationBlocks, std::shared_ptr<SampleTime> sampleTime, 
                            std::shared_ptr<SimulationOptions> simulationOptions,
                            double firstTimeStep = 1e-6, bool activateEvents=true, double eventTolerance=1e-6,
                            double maximumTimeStep = std::numeric_limits<double>::infinity());

            // The same time computed in two ways can have different rounding. The known time hits are replaced by their aligned
            // values.
            void AlignKnownTimeHits(const std::function<double(double)>& alignTime);
            
            void UpdateStatesToNextTimeHits();
            // Solves the step from currentTime, starting with the states and inputs that the blocks have now. The step does not
            // pass the next time hit of the discrete blocks that share signals with the continuous ones.
            void DoStep(double currentTime, double timeStep, double nextDiscreteTimeHit = std::numeric_limits<double>::infinity());

            double GetNextTimeHit() const;
            double GetNextSuggestedTimeStep() const;
    };
} // namespace PySysLinkBase


#endif /* SRC_BASIC_ODE_SOLVER */
