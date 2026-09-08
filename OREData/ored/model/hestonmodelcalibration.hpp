/*
 Copyright (C) 2025 Quaternion Risk Management Ltd
 All rights reserved.

 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License.  You should have received a
 copy of the license along with this program.
 The license is also available online at <http://opensourcerisk.org>

 This program is distributed on the basis that it will form a useful
 contribution to risk analytics and model standardisation, but WITHOUT
 ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 FITNESS FOR A PARTICULAR PURPOSE. See the license for more details.
*/

/*! \file ored/model/hestonmodelcalibration.hpp
    \brief build and calibrate a single Heston model
    \ingroup utilities
*/

#pragma once

#include <ored/model/assetmodelbuilderbase.hpp>

#include <qle/pricingengines/varianceswapgeneralreplicationengine.hpp>
#include <qle/models/irmodel.hpp>

#include <ql/models/equity/hestonmodel.hpp>
#include <ql/models/equity/piecewisetimedependenthestonmodel.hpp>

namespace ore {
namespace data {

using namespace QuantLib;
using namespace QuantExt;

/*! This class provides three Heston Model calibration approaches

   1) Variance curve fit followed by usual calibration

      We first fit three of the model parameters (theta, kappa, v0) to the variance curve, using
      - market variances computed from the option surface as implemented in the replicating variance swap engine in ORE
      - the expected variance of the Heston model, E[v(T)] = theta * T + (v0 - theta) * (1 - exp(-kappa * T)) / kappa
      See https:://ssrn.com//abstract=2255550

      We then use the resulting theta, kappa and v0 to overwrite the Heston model parameter initial values
      and run a full calibration, varying all 5 model parameters ((theta, kappa, sigma, rho, v0).
      If these initial theta and kappa parameters lead to a Feller constraint violation with the initial value of sigma,
      then we modify sigma to ensure rhe constraint is satisfied at least initially.

      While computing market variances from the option surface we check for arbitrage, i.e. whether cumulative
      variance as a function time decreases at some point. If so, then we log an ALERT but continue.

      With these starting points we calibrate the full Heston model as usual, using LevenbergMarquardt.
      Any subset of the parameters can be kept fixed in this process.

      Note that we can choose to relax the Feller constraint continuously from its original value 1 down to 0,
      i.e. no constraint.
      
   2) Randomised initial values

      Alternatively, we randomise inital values and run the calibration repeatedly using LevenbergMarquardt
      (again any subset of parameters can be kept fixed). The best barameter set is kept.
      This method is used when argument restarts > 0.

   3) If we need to calibrate to multiple expiries, we optionally run a subsequent bootstrap, i.e.
      calibration with time-dependent Heston parameters

 */
class HestonModelCalibration {
public:
    HestonModelCalibration(
        const std::string& indexName, const ext::shared_ptr<GeneralizedBlackScholesProcess>& process,
        const std::vector<Period>& expiries = {3 * Months, 6 * Months, 1 * Years, 2 * Years, 3 * Years, 5 * Years},
        const std::set<Date>& effectiveSimulationDates = {}, const std::string& referenceCalibrationGrid = {},
        const std::vector<Real>& moneyness = {-2.0, -1.0, 0.0, 1.0, 2.0},
        const std::vector<Period>& varianceTerms = {1 * Months, 2 * Months, 3 * Months, 6 * Months, 9 * Months,
                                                    1 * Years, 15 * Months, 18 * Months, 21 * Months, 2 * Years,
                                                    4 * Years, 5 * Years, 6 * Years, 7 * Years, 10 * Years},
        // theta, kappa, sigma, rho, v0 (same order as in the Heston model, not the Heston process)
        const std::vector<Real>& initialValues = {0.04, 1.0, 0.5, -0.9, 0.04},
        const std::vector<bool>& fixedValues = {false, false, false, false, false},
        const std::string& calibrationMethod = "ConstantBestFit",
        const std::vector<Real>& maximumInitialValues = {0.1, 20, 3, 0.9, 0.1}, Real relaxedFellerConstraint = 1.0,
        Size maxCalibrationAttempts = 0, Real earlyExitThreshold = 0.005, Real maxAcceptableError = 0.05,
        const HestonProcess::Discretization& discretization = HestonProcess::QuadraticExponential,
        const ext::shared_ptr<IrModel>& ir_r = {}, const ext::shared_ptr<IrModel>& ir_q = {},
        const Matrix& ir_h_corr = {}, const std::size_t genericMcEngineSamples = 8192,
        const std::size_t genericMcEngineTimeStepsPerYear = 24, const bool dontCalibrate = false)
        : indexName_(indexName), process_(process), expiries_(expiries),
          effectiveSimulationDates_(effectiveSimulationDates), referenceCalibrationGrid_(referenceCalibrationGrid),
          moneyness_(moneyness), varianceTerms_(varianceTerms), initialValues_(initialValues),
          fixedValues_(fixedValues), calibrationMethod_(calibrationMethod), maximumInitialValues_(maximumInitialValues),
          relaxedFellerConstraint_(relaxedFellerConstraint), maxCalibrationAttempts_(maxCalibrationAttempts),
          earlyExitThreshold_(earlyExitThreshold), maxAcceptableError_(maxAcceptableError),
          discretization_(discretization), ir_r_(ir_r), ir_q_(ir_q), ir_h_corr_(ir_h_corr),
          genericMcEngineSamples_(genericMcEngineSamples),
          genericMcEngineTimeStepsPerYear_(genericMcEngineTimeStepsPerYear), dontCalibrate_(dontCalibrate) {}

    ext::shared_ptr<HestonModel> model();

    // Piecewise calibration on top of best fit with constant parameters
    ext::shared_ptr<PiecewiseTimeDependentHestonModel> ptdModel(const ext::shared_ptr<HestonModel>& m);

    const AssetModelCalibrationResults& results() const { return results_; }
    const AssetModelCalibrationResults& piecewiseResults() const { return piecewiseResults_; }

    std::vector<Real> curveTimes() const { return curveTimes_; }
    std::vector<std::pair<Real, Real>> volTimesStrikes() const { return volTimesStrikes_; }

private:
    class VarianceCalculator : public GeneralisedReplicatingVarianceSwapEngine {
    public:
        VarianceCalculator(const ext::shared_ptr<GeneralizedBlackScholesProcess>& process)
            : GeneralisedReplicatingVarianceSwapEngine(ext::shared_ptr<Index>(), process,
                                                       process->riskFreeRate()) {
	    settings_.bounds = VarSwapSettings::Bounds::Fixed;
            settings_.fixedMinStdDevs = -3.0;
            settings_.fixedMaxStdDevs = +3.0;
            settings_.priceThreshold = 1e-10;
        }

        Real futureVariance(const Date& maturity) const { return calculateFutureVariance(maturity); }
    };

    // 1) calibrate theta, kappa and v0 to the variance curve, use as initial values for step 2)
    // 2) calibrate the full model  
    ext::shared_ptr<HestonModel> model1();

    // Randomised initial values, calibrate the model repeatedly and keep best result  
    ext::shared_ptr<HestonModel> model2();

    void buildHelpers();
    void buildExpectedVariances();
    void logCalibration(AssetModelCalibrationResults& results);
    Real getRMSE();
  
    // Inputs
    std::string indexName_;
    ext::shared_ptr<GeneralizedBlackScholesProcess> process_;
    std::vector<Period> expiries_;
    std::set<Date> effectiveSimulationDates_;
    std::string referenceCalibrationGrid_;
    std::vector<Date> expiryDates_;
    std::vector<Real> moneyness_;
    std::vector<Real> strikes_; // expiryDates * moneyness
    std::vector<Real> weights_; // expiryDates * moneyness
    std::vector<Period> varianceTerms_;
    std::vector<Real> initialValues_;
    std::vector<bool> fixedValues_;
    std::string calibrationMethod_;
    std::vector<Real> maximumInitialValues_;
    Real relaxedFellerConstraint_;
    Size maxCalibrationAttempts_;
    Real earlyExitThreshold_;
    Real maxAcceptableError_;
    HestonProcess::Discretization discretization_;
    // for stoch ir calibration (and only for this case)
    ext::shared_ptr<IrModel> ir_r_,ir_q_;
    Matrix ir_h_corr_;
    std::size_t genericMcEngineSamples_ = 8192;
    std::size_t genericMcEngineTimeStepsPerYear_ = 24;
    //
    bool dontCalibrate_;

    // Results
    std::vector<ext::shared_ptr<CalibrationHelper>> helpers_;
    std::vector<Time> varianceTimes_;
    std::vector<Real> annualisedVariances_;
    AssetModelCalibrationResults results_, piecewiseResults_;
    std::vector<Real> curveTimes_;                       // curve times (notification filtering)
    std::vector<std::pair<Real, Real>> volTimesStrikes_; // volTimesStrikes (notification filtering)
};

class RelaxedFellerConstraint : public Constraint {
private:
    class Impl final : public Constraint::Impl {
    public:
        Impl(Real epsilon) : epsilon_(epsilon) {}
        bool test(const Array& params) const override {
            const Real theta = params[0];
            const Real kappa = params[1];
            const Real sigma = params[2];

            // return (sigma >= 0.0 && sigma*sigma < 2.0*kappa*theta);
            return (sigma >= 0.0 && epsilon_ * sigma * sigma < 2.0 * kappa * theta);
        }

    private:
        Real epsilon_;
    };

public:
    RelaxedFellerConstraint(Real epsilon = 1.0)
        : Constraint(ext::shared_ptr<Constraint::Impl>(new RelaxedFellerConstraint::Impl(epsilon))) {
        QL_REQUIRE(epsilon > 0.0 && epsilon <= 1.0, "epsilon " << epsilon << " out of range [0,1]");
    }
};

} // namespace data
} // namespace ore
