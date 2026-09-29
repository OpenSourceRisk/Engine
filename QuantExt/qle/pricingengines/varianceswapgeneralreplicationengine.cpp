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

/*! \file qle/pricingengines/varianceswapgeneralreplicationengine.cpp
    \brief equity variance swap engine
    \ingroup engines
*/

#include <qle/pricingengines/varianceswapgeneralreplicationengine.hpp>

#include <ql/math/integrals/gausslobattointegral.hpp>
#include <ql/math/integrals/segmentintegral.hpp>
#include <ql/pricingengines/blackformula.hpp>
#include <ql/time/daycounters/actualactual.hpp>

namespace QuantExt {
using namespace QuantLib;

GeneralisedReplicatingVarianceSwapEngine::GeneralisedReplicatingVarianceSwapEngine(
    const QuantLib::ext::shared_ptr<Index>& index,
    const QuantLib::ext::shared_ptr<GeneralizedBlackScholesProcess>& process,
    const Handle<YieldTermStructure>& discountingTS, const VarSwapSettings settings, const bool staticTodaysSpot,
    const bool generateAdditionalResults, const bool isVariance)
    : VarianceSwapBaseEngine(index, discountingTS, staticTodaysSpot, generateAdditionalResults, isVariance),
      process_(process), settings_(settings) {

    QL_REQUIRE(process_, "GeneralisedReplicatingVarianceSwapEngine: Black-Scholes process not present.");

    registerWith(process_);
}

Real GeneralisedReplicatingVarianceSwapEngine::todaysSpot() const { return process_->x0(); }

Real GeneralisedReplicatingVarianceSwapEngine::calculateFutureVariance(const Date& maturity) const {

    // calculate maturity time

    Date today = QuantLib::Settings::instance().evaluationDate();
    Real T = ActualActual(ActualActual::ISDA).yearFraction(today, maturity);

    // calculate forward

    Real F = process_->x0() / process_->riskFreeRate()->discount(T) * process_->dividendYield()->discount(T);

    // set up integrator

    QuantLib::ext::shared_ptr<Integrator> integrator;
    if (settings_.scheme == VarSwapSettings::Scheme::GaussLobatto) {
        integrator = QuantLib::ext::make_shared<GaussLobattoIntegral>(settings_.maxIterations, QL_MAX_REAL, settings_.accuracy);
    } else if (settings_.scheme == VarSwapSettings::Scheme::Segment) {
        integrator = QuantLib::ext::make_shared<SegmentIntegral>(settings_.steps);
    } else {
        QL_FAIL("GeneralisedReplicationVarianceSwapEngine: internal error, unknown scheme");
    }

    // set up replication integrand

    auto replication = [F, T, this](Real K) {
        if (K < 1E-10)
            return 0.0;
        return blackFormula(K < F ? Option::Put : Option::Call, K, F,
                            std::sqrt(std::max(0.0, process_->blackVolatility()->blackVariance(T, K, true)))) /
               (K * K);
    };

    // determine lower and upper integration bounds

    Real lower = F, upper = F;

    if (settings_.bounds == VarSwapSettings::Bounds::Fixed) {
        Real tmp = std::max(0.01, T);
        Real stdDev = std::max(0.01, process_->blackVolatility()->blackVol(tmp, F, true)) * std::sqrt(tmp);
        lower = F * std::exp(settings_.fixedMinStdDevs * stdDev);
        upper = F * std::exp(settings_.fixedMaxStdDevs * stdDev);
    } else if (settings_.bounds == VarSwapSettings::Bounds::PriceThreshold) {
        Size i = 0, j = 0;
        for (; i < settings_.maxPriceThresholdSteps && replication(lower) > settings_.priceThreshold; ++i)
            lower *= (1.0 - settings_.priceThresholdStep);
        for (; j < settings_.maxPriceThresholdSteps && replication(upper) > settings_.priceThreshold; ++j)
            upper *= (1.0 + settings_.priceThresholdStep);
        QL_REQUIRE(i < settings_.maxPriceThresholdSteps && j < settings_.maxPriceThresholdSteps,
                   "GeneralisedReplicatingVarianceSwapEngine(): far otm call / put prices do not go to zero, put("
                       << lower << ")=" << replication(lower)
                       << " (vol=" << process_->blackVolatility()->blackVol(T, lower, true) << "), call(" << upper
                       << ")=" << replication(upper)
                       << ", vol=" << process_->blackVolatility()->blackVol(T, upper, true) << ", threshold is "
                       << settings_.priceThreshold << ", check validity of volatility surface (are vols exploding?)");
    } else {
        QL_FAIL("GeneralisedReplicationVarianceSwapEngine: internal error, unknown bounds");
    }

    // additional result: vol smile at maturity

    if (generateAdditionalResults_) {
        std::vector<Real> volSmileStrikes;
        std::vector<Real> volSmileVolatilities;
        constexpr Size N = 50;
        for (Size i = 0; i < N; ++i) {
            Real K = lower + (upper - lower) / static_cast<Real>(N) * static_cast<Real>(i);
            volSmileStrikes.push_back(K);
            volSmileVolatilities.push_back(process_->blackVolatility()->blackVol(T, K, true));
        }
        results_.additionalResults["VolatilitySmile.Strikes"] = volSmileStrikes;
        results_.additionalResults["VolatilitySmile.Volatilities"] = volSmileVolatilities;
    }

    // calculate the integration integral

    try {
        Real res = 0.0;
        if (!close_enough(lower, F))
            res += integrator->operator()(replication, lower, F);
        if (!close_enough(upper, F))
            res += integrator->operator()(replication, F, upper);
        return 2.0 / T * res;
    } catch (const std::exception& e) {
        QL_FAIL("GeneralisedReplicatingVarianceSwapEngine(): error during calculation, check volatility input and "
                "resulting replication integrand: "
                << e.what());
    }
}

} // namespace QuantExt
