#ifndef SRC_CONTINUOUS_AND_ODE_ODEINT_IMPLICIT_STEP_SOLVER
#define SRC_CONTINUOUS_AND_ODE_ODEINT_IMPLICIT_STEP_SOLVER


#include <algorithm>
#include <cmath>
#include <tuple>
#include <vector>
#include <functional>
#include "IOdeStepSolver.h"
#include <boost/numeric/odeint.hpp>
#include <utility>
#include <boost/numeric/ublas/vector.hpp>
#include <boost/numeric/ublas/io.hpp>

namespace PySysLinkBase
{
    template <typename T> 
    class OdeintImplicitStepSolver : public IOdeStepSolver
    {
        private:
            std::shared_ptr<T> controlledStepper;

            typedef boost::numeric::ublas::vector<double> state_type;
            typedef boost::numeric::ublas::matrix<double> matrix_type;

        public:
            OdeintImplicitStepSolver(std::shared_ptr<T> controlledStepper)
            {
                this->controlledStepper = controlledStepper;
            }

            virtual bool IsJacobianNeeded() const 
            {
                return true;
            }

            virtual std::tuple<bool, std::vector<double>, double> SolveStep(std::function<std::vector<double>(std::vector<double>, double)> system, 
                                                                    std::vector<double> states_0, double currentTime, double timeStep)
            {
                throw std::runtime_error("Jacobian needed for implicit odeint method");
            }


            

            std::tuple<bool, std::vector<double>, double> SolveStep(std::function<std::vector<double>(std::vector<double>, double)> system, 
                                                                    std::function<std::vector<std::vector<double>>(std::vector<double>, double)> systemJacobian, 
                                                                    std::vector<double> states_0, double currentTime, double timeStep)
            {
                // The time is one more state, whose derivative is 1, so odeint gets a system that does not depend on time.
                // The other way is to give it the derivative with respect to time, but the rosenbrock4 of odeint has
                // the sign of one of its coefficients (d4) wrong, and it loses its order.
                const std::size_t stateNumber = states_0.size();

                auto getStates = [&](const state_type& x) {
                    return std::vector<double>(x.begin(), x.begin() + stateNumber);
                };

                std::function<void(const state_type&, state_type&, double)> odeintSystem = [&](const state_type& x, state_type& dxdt, double) {
                    const std::vector<double> derivatives = system(getStates(x), x(stateNumber));
                    dxdt.resize(stateNumber + 1);
                    std::copy(derivatives.begin(), derivatives.end(), dxdt.begin());
                    dxdt(stateNumber) = 1.0;
                };

                std::function<void(const state_type&, matrix_type&, double, state_type&)> odeintJacobian = [&](const state_type& x, matrix_type& jacobian, double, state_type& dfdt) {
                    const std::vector<double> states = getStates(x);
                    const double time = x(stateNumber);
                    const std::vector<std::vector<double>> statesJacobian = systemJacobian(states, time);

                    const double timeIncrement = std::max(1e-4 * timeStep, 1e-9 * std::abs(time));
                    const std::vector<double> derivatives = system(states, time);
                    const std::vector<double> nextDerivatives = system(states, time + timeIncrement);

                    jacobian = boost::numeric::ublas::zero_matrix<double>(stateNumber + 1, stateNumber + 1);
                    for (std::size_t i = 0; i < stateNumber; ++i)
                    {
                        for (std::size_t j = 0; j < stateNumber; ++j)
                        {
                            jacobian(i, j) = statesJacobian[i][j];
                        }
                        jacobian(i, stateNumber) = (nextDerivatives[i] - derivatives[i]) / timeIncrement;
                    }
                    dfdt = boost::numeric::ublas::zero_vector<double>(stateNumber + 1);
                };

                state_type x(stateNumber + 1);
                std::copy(states_0.begin(), states_0.end(), x.begin());
                x(stateNumber) = currentTime;
                double time = currentTime;
                double dt = timeStep;

                const boost::numeric::odeint::controlled_step_result result = this->controlledStepper->try_step(std::make_pair(odeintSystem, odeintJacobian), x, time, dt);

                system(states_0, currentTime); // Set initial states again, may be optimized

                return {result == boost::numeric::odeint::success, getStates(x), dt};
            }
    };
} // namespace PySysLinkBase

#endif /* SRC_CONTINUOUS_AND_ODE_ODEINT_IMPLICIT_STEP_SOLVER */
