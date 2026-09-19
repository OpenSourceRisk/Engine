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

#include <ql/math/integrals/gausslobattointegral.hpp>
#include <ql/mathconstants.hpp>
#include <ql/time/calendars/jointcalendar.hpp>
#include <ql/time/daycounters/actualactual.hpp>

#include <cmath>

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

SemiAnalyticalHestonVolatilitySwapEngine::SemiAnalyticalHestonVolatilitySwapEngine(
    const QuantLib::ext::shared_ptr<Index>& index, const Handle<GenericHestonModel>& model,
    const Handle<YieldTermStructure>& discountingTS, const bool staticTodaysSpot, const bool generateAdditionalResults)
    : VarianceSwapBaseEngine(index, discountingTS, staticTodaysSpot, generateAdditionalResults), model_(model) {

    QL_REQUIRE(!model_.empty(), "SemiAnalyticalHestonVolatilitySwapEngine: Heston process not present.");

    registerWith(model_);
}

Real SemiAnalyticalHestonVolatilitySwapEngine::todaysSpot() const { return model_->s0(); }

void SemiAnalyticalHestonVolatilitySwapEngine::calculate() const {

    QL_REQUIRE(!discountingTS_.empty(), "Empty discounting term structure handle");

    results_.value = 0.0;

    Date today = Settings::instance().evaluationDate();
    if (today >= arguments_.maturityDate)
        return;

    Calendar jointCal = JointCalendar(arguments_.calendar, index_->fixingCalendar());
    DayCounter dc = ActualActual(ActualActual::ISDA);

    // constant Heston parameters
    const Real v0 = model_->v0(); // sigma_0^2
    const Real kappa = model_->kappa(0.0);
    const Real theta = model_->theta(0.0); // theta^2
    const Real sigma = model_->sigma(0.0);
    QL_REQUIRE(sigma > 1.0e-12, "SemiAnalyticalHestonVolatilitySwapEngine: sigma must be positive.");

    const Real tFuture = dc.yearFraction(today, arguments_.maturityDate);

    // t, use ACT/ACT
    Real tStart = 0.0;   // today -> start of the accrual window
    Real tFwd = tFuture; // length of the future measurement window
    Real accIntegratedVar = 0.0;
    Real tTotal = dc.yearFraction(arguments_.startDate, arguments_.maturityDate);

    if (arguments_.startDate > today) {
        tStart = dc.yearFraction(today, arguments_.startDate);
        tFwd = dc.yearFraction(arguments_.startDate, arguments_.maturityDate);
        /*tTotal =
            static_cast<Real>(jointCal.businessDaysBetween(arguments_.startDate, arguments_.maturityDate, true, true)) /
            252.0;*/
    } else if (arguments_.startDate < today) {
        /*tTotal =
            static_cast<Real>(jointCal.businessDaysBetween(arguments_.startDate, arguments_.maturityDate, true, true)) /
            252.0;
        Real accTime =
            static_cast<Real>(jointCal.businessDaysBetween(arguments_.startDate, today, true, true)) / 252.0;*/
        Real accVar = calculateAccruedVariance(jointCal);
        Real tAcc = dc.yearFraction(arguments_.startDate, today);
        accIntegratedVar = accVar * tAcc;
        if (generateAdditionalResults_)
            results_.additionalResults["accruedVariance"] = accVar;
    } else {
        tTotal = tFuture;
    }

    // Laplace transform of the total annualized realised variance V_total = (I_acc + I_fut)/tTotal
    // (Brockhaus & Long, "Volatility swaps made simple"). lambda is conjugate to V_total, and we set
    // q = lambda / tTotal.
    // E[exp(-lambda * V_total)] = exp(-lambda * I_acc / tTotal) * A * exp(-q * v0 * B)
    // if the start date equal to the valuation date, the formula matches equation 14 (with additional /T term for annualisation) in the paper.
    // For a forward window the future part is measured over [tStart, tStart+tFwd];
    // conditioning on the (random) variance v_{tStart} and taking the CIR expectation over it yields the level factor
    // below, which reduces to exp(-q*v0*B) when tStart == 0.
    const Real p = 2.0 * kappa * theta / (sigma * sigma);
    // usd logLaplace to prevent near-zero precision loss
    auto logLaplace = [&](Real lambda) -> Real {
        const Real q = lambda / tTotal;
        const Real phi = std::sqrt(kappa * kappa + 2.0 * q * sigma * sigma);
        // Stable calculation of phi - kappa
        const Real phiMinusKappa = 2.0 * q * sigma * sigma / (phi + kappa);
        const Real e = std::exp(-phi * tFwd); // Prevent overflow
        const Real onem1 = -std::expm1(-phi * tFwd);
        const Real D = (kappa + phi) * onem1 + 2.0 * phi * e;
        const Real B = 2.0 * onem1 / D;
        // Use log1p to avoid cancellation when q -> 0.
        const Real x = -phiMinusKappa * onem1 / (2.0 * phi);
        const Real logA = p * (-std::log1p(x) - 0.5 * phiMinusKappa * tFwd);
        Real logLevel;
        if (tStart < 1.0e-12) {
            logLevel = -q * v0 * B;
        } else {
            const Real b = q * B;
            const Real ekTs = std::exp(-kappa * tStart);
            // 1/c = sigma^2 (1 - e^{-kappa tStart}) / (2 kappa); expm1 for stability, kappa->0 safe
            const Real cInv = kappa < 1.0e-10 ? 0.5 * sigma * sigma * tStart
                                              : sigma * sigma * (-std::expm1(-kappa * tStart)) / (2.0 * kappa);
            const Real denom = 1.0 + b * cInv; // (c + b)/c
            logLevel = -p * std::log(denom) - v0 * ekTs * b / denom;
        }
        return -lambda * accIntegratedVar / tTotal + logA + logLevel;
    };

    Real EVtotal = 0.0;
    if (tStart > 1.0e-12) {
        const Real EIToMaturity = calculateFutureVariance(arguments_.maturityDate) * tFuture;

        const Real EIToStart = calculateFutureVariance(arguments_.startDate) * tStart;

        EVtotal = (EIToMaturity - EIToStart) / tTotal;
    } else {
        const Real EIfut = calculateFutureVariance(arguments_.maturityDate) * tFwd;

        EVtotal = (accIntegratedVar + EIfut) / tTotal;
    }

    // Substitute lambda = u^2 to prevent goes to infinity when lambda -> 0
    auto g = [&](Real u) -> Real {
        if (u < 1.0e-6)
            return EVtotal;
        const Real lambda = u * u;
        return -std::expm1(logLaplace(lambda)) / (u * u);
    };

    const Real tailVolTol = 1.0e-8; // target tail bias in decimal volatility units
    const Real UmaxCap = 1.0e4; 
    Real Umax = 200.0;
    Real Ltail = std::exp(logLaplace(Umax * Umax));
    while (Ltail / (Umax * std::sqrt(M_PI)) > tailVolTol && Umax < UmaxCap) {
        Umax *= 2.0;
        Ltail = std::exp(logLaplace(Umax * Umax));
    }

    GaussLobattoIntegral integrator(10000, 1.0e-8);
    const Real integral = integrator(g, 1.0e-12, Umax) + 1.0 / Umax;
    const Real fairVolatility = integral / std::sqrt(M_PI);

    const DiscountFactor df = discountingTS_->discount(arguments_.maturityDate);
    const Real multiplier = arguments_.position == Position::Long ? 1.0 : -1.0;
    const Real volatilityStrike = std::sqrt(arguments_.strike);

    results_.value = multiplier * df * arguments_.notional * 100.0 * (fairVolatility - volatilityStrike);
    results_.variance = fairVolatility * fairVolatility;

    if (generateAdditionalResults_) {
        results_.additionalResults["FairVolatility"] = fairVolatility;
        results_.additionalResults["FairVariance"] = EVtotal;
        results_.additionalResults["MaturityDiscountFactor"] = df;
        results_.additionalResults["VolatilityStrike"] = volatilityStrike;
        results_.additionalResults["VarianceNotional"] = arguments_.notional / (2.0 * 100.0 * volatilityStrike);
        results_.additionalResults["VegaNotional"] = arguments_.notional;
        results_.additionalResults["HestonV0"] = v0;
        results_.additionalResults["HestonTheta"] = theta;
        results_.additionalResults["HestonKappa"] = kappa;
        results_.additionalResults["HestonSigma"] = sigma;
        results_.additionalResults["TailUpperCutoff"] = Umax;
    }
}

Real SemiAnalyticalHestonVolatilitySwapEngine::calculateFutureVariance(const Date& maturity) const {
    Date today = Settings::instance().evaluationDate();
    Real T = ActualActual(ActualActual::ISDA).yearFraction(today, maturity);
    Real v0 = model_->v0();
    Real theta = model_->theta(0.0);
    Real kappa = model_->kappa(0.0);
    if (kappa < 1.0e-10)
        return v0;
    return theta + (v0 - theta) * (1.0 - std::exp(-kappa * T)) / (kappa * T);
}

} // namespace QuantExt
