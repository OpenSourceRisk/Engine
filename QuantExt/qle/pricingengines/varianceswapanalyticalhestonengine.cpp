/*
  Copyright (C) 2018 Quaternion Risk Management Ltd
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

/*! \file qle/pricingengines/varianceswapanalyticalhestonengine.cpp
    \brief analytical heston variance swap engine
    \ingroup engines
*/

#include <qle/pricingengines/varianceswapanalyticalhestonengine.hpp>

#include <ql/time/daycounters/actualactual.hpp>

namespace QuantExt {
using namespace QuantLib;

AnalyticalHestonVarianceSwapEngine::AnalyticalHestonVarianceSwapEngine(const QuantLib::ext::shared_ptr<Index>& index,
                                                                       const Handle<GenericHestonModel>& model,
                                                                       const Handle<YieldTermStructure>& discountingTS,
                                                                       const bool staticTodaysSpot,
                                                                       const bool generateAdditionalResults)
    : VarianceSwapBaseEngine(index, discountingTS, staticTodaysSpot, generateAdditionalResults), model_(model) {

    QL_REQUIRE(!model_.empty(), "AnalyticalHestonVarianceSwapEngine: Heston process not present.");

    registerWith(model_);
}

Real AnalyticalHestonVarianceSwapEngine::todaysSpot() const { return model_->s0(); }

Real AnalyticalHestonVarianceSwapEngine::calculateFutureVariance(const Date& maturity) const {

    // calculate maturity time

    Date today = QuantLib::Settings::instance().evaluationDate();
    Real T = ActualActual(ActualActual::ISDA).yearFraction(today, maturity);

    // Fair future variance under the constant Heston model is the annualised expected
    // integrated variance, which depends only on v0, theta, kappa (independent of sigma, rho):
    // E[ (1/T) int_0^T v_s ds ] = theta + (v0 - theta) * (1 - exp(-kappa * T)) / (kappa * T)

    Real v0 = model_->v0();
    Real theta = model_->theta(0.0);
    Real kappa = model_->kappa(0.0);

    Real annualisedVariance;
    if (kappa < 1.0e-10) {
        // For non-reverting case to avoid divide by 0
        annualisedVariance = v0;
    } else {
        annualisedVariance = theta + (v0 - theta) * (1.0 - std::exp(-kappa * T)) / (kappa * T);
    }

    if (generateAdditionalResults_) {
        results_.additionalResults["HestonV0"] = v0;
        results_.additionalResults["HestonTheta"] = theta;
        results_.additionalResults["HestonKappa"] = kappa;
    }

    return annualisedVariance;

}

} // namespace QuantExt
