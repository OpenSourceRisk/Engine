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

/*! \file qle/pricingengines/variancecapfloorfatoneengine.cpp
    \brief semi-analytical fatone variance cap/floor engine
    \ingroup engines
*/

#include <qle/pricingengines/variancecapfloorfatoneengine.hpp>

#include <ql/math/comparison.hpp>
#include <ql/math/integrals/gausslobattointegral.hpp>
#include <ql/mathconstants.hpp>
#include <ql/time/calendars/jointcalendar.hpp>
#include <ql/time/daycounters/actualactual.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace QuantExt {
using namespace QuantLib;

SemiAnalyticalVarianceCapFloorFatoneEngine::SemiAnalyticalVarianceCapFloorFatoneEngine(
    const QuantLib::ext::shared_ptr<Index>& index, const Handle<GenericHestonModel>& model,
    const Handle<YieldTermStructure>& discountingTS, const VarCapFloorSettings& settings,
    const bool staticTodaysSpot, const bool generateAdditionalResults, const bool isVariance)
    : VarianceSwapBaseEngine(index, discountingTS, staticTodaysSpot, generateAdditionalResults, isVariance),
      model_(model), settings_(settings) {

    QL_REQUIRE(!model_.empty(), "SemiAnalyticalVarianceCapFloorFatoneEngine: Heston process not present.");

    registerWith(model_);
}

Real SemiAnalyticalVarianceCapFloorFatoneEngine::todaysSpot() const { return model_->s0(); }

Real SemiAnalyticalVarianceCapFloorFatoneEngine::calculateFutureVariance(const Date& maturity) const {

    Date today = QuantLib::Settings::instance().evaluationDate();
    Real T = ActualActual(ActualActual::ISDA).yearFraction(today, maturity);

    // E[ (1/T) int_0^T v_s ds ] = theta + (v0 - theta) * (1 - exp(-kappa * T)) / (kappa * T)
    Real v0 = model_->v0();
    Real theta = model_->theta(0.0);
    Real kappa = model_->kappa(0.0);

    Real annualisedVariance;
    if (T < 1.0e-12 || kappa < 1.0e-10) {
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

std::complex<Real>
SemiAnalyticalVarianceCapFloorFatoneEngine::integratedVarianceCharacteristicFunction(Real xi, Time tStart,
                                                                                     Time tau) const {
    
    // Follow the same approach in ql/experimental/varianceoption/integratedhestonvarianceoptionengine
    // E[exp(-i * xi * I)], I = int_{tStart}^{tStart + tau} v_u du
    typedef std::complex<Real> Complex;
    const Complex ui(0.0, 1.0);

    if (tau <= 0.0)
        return Complex(1.0, 0.0);

    const Real eps = model_->sigma(0.0);
    const Real chi = model_->kappa(0.0);
    const Real theta = model_->theta(0.0);
    const Real v0 = model_->v0();

    const Complex q = ui * xi;

    // deterministic variance
    if (eps < 1.0e-12) {
        const Real ekTs = std::exp(-chi * tStart);
        const Real vStart = theta + (v0 - theta) * ekTs;
        const Real EI = chi < 1.0e-10 ? vStart * tau : theta * tau + (vStart - theta) * (-std::expm1(-chi * tau)) / chi;
        return std::exp(-q * EI);
    }

    const Real eps2 = eps * eps;
    const Real ss = 2.0 * chi * theta / eps2;

    // phi = 2 * zita
    const Complex phi = std::sqrt(Complex(chi * chi, 0.0) + 2.0 * eps2 * q);
    const Complex phiMinusChi = 2.0 * eps2 * q / (phi + chi);
    const Complex e = std::exp(-phi * tau);
    const Complex gamma = 1.0 - e;
    const Complex beta = 0.5 * ((chi + phi) + e * phiMinusChi);
    const Complex B = gamma / beta;
    const Complex x = -phiMinusChi * gamma / (2.0 * phi);
    const Complex logA = ss * (-std::log(1.0 + x) - 0.5 * phiMinusChi * tau);

    Complex logLevel;
    if (tStart < 1.0e-12) {
        logLevel = -q * v0 * B;
    } else {
        // Forward start: condition on v_tStart, CIR Laplace transform
        const Complex b = q * B;
        const Real ekTs = std::exp(-chi * tStart);
        const Real cInv = chi < 1.0e-10 ? 0.5 * eps2 * tStart : eps2 * (-std::expm1(-chi * tStart)) / (2.0 * chi);
        const Complex denom = 1.0 + b * cInv;
        logLevel = -ss * std::log(denom) - v0 * ekTs * b / denom;
    }

    return std::exp(logA + logLevel);
}

Real SemiAnalyticalVarianceCapFloorFatoneEngine::undiscountedOptionValue(Real level, bool isCall,
                                                                         Real accruedIntegratedVariance, Time tStart,
                                                                         Time tau, Time tTotal) const {
    // Follow the same approach as IvopOneDim in ql/experimental/varianceoption/integralhestonvarianceoptionengine:
    // price the put on the integrated variance by Fourier inversion, get the call by put-call parity.
    // RV = (accruedIntegratedVariance + I) / tTotal, I = int_{tStart}^{tStart + tau} v_u du
    // E[max(RV - level, 0)] = E[max(I - K, 0)] / tTotal
    // E[max(level - RV, 0)] = E[max(K - I, 0)] / tTotal, with K = level * tTotal - accruedIntegratedVariance
    typedef std::complex<Real> Complex;
    const Complex ui(0.0, 1.0);

    QL_REQUIRE(tTotal > 0.0, "SemiAnalyticalVarianceCapFloorFatoneEngine: tTotal (" << tTotal << ") must be positive");

    const Real K = level * tTotal - accruedIntegratedVariance;

    if (tau <= 0.0)
        return (isCall ? std::max(-K, 0.0) : std::max(K, 0.0)) / tTotal;

    // E[I] over the future window, forward start aware (vero term in IvopOneDim)
    const Real chi = model_->kappa(0.0);
    const Real theta = model_->theta(0.0);
    const Real v0 = model_->v0();
    const Real vStart = theta + (v0 - theta) * std::exp(-chi * tStart);
    const Real EI =
        chi < 1.0e-10 ? vStart * tau : theta * tau + (vStart - theta) * (-std::expm1(-chi * tau)) / chi;

    if (K <= 0.0)
        return (isCall ? EI - K : 0.0) / tTotal;

    // put = E[max(K - I, 0)] = K/2 + (1/pi) int_0^inf Re[ cf(xi) * (e^{i xi K} - 1) / (i xi)^2 ] dxi
    // The -K/(i xi) part of the payoff transform is integrated analytically: since I > 0 a.s.,
    // (1/pi) int_0^inf Re[cf(xi) * (-K/(i xi))] dxi = K/2 (Gil-Pelaez). The remaining integrand
    // decays like 1/xi^2, so truncation stays accurate even when |cf| ~ 1 (small vol of vol).
    const Real scale = std::max(K, EI);
    auto integrand = [&](Real xi) -> Real {
        if (xi * scale < 1.0e-6) {
            // xi -> 0 limit: Re[(1 - i xi EI) * (K/(i xi) + K^2/2 + O(xi))] = K^2/2 - K * EI
            return 0.5 * K * K - K * EI;
        }
        const Complex u = ui * xi;
        return std::real(integratedVarianceCharacteristicFunction(xi, tStart, tau) * (std::exp(u * K) - 1.0) /
                         (u * u));
    };

    // |integrand| <= 2 |cf| / xi^2, so the tail beyond X is bounded by 2 |cf(X)| / (pi X)
    Real upperBound = settings_.initialUpperBound;
    auto tailEstimate = [&](Real xi) {
        return 2.0 * std::abs(integratedVarianceCharacteristicFunction(xi, tStart, tau)) / (M_PI * xi);
    };
    while (tailEstimate(upperBound) > settings_.tailTolerance && upperBound < settings_.maxUpperBound)
        upperBound = std::min(2.0 * upperBound, settings_.maxUpperBound);

    // integrate over segments of one oscillation period of e^{i xi K} for robustness
    GaussLobattoIntegral integrator(settings_.maxEvaluations, settings_.integrationAccuracy);
    const Real period = 2.0 * M_PI / K;
    Real integral = 0.0;
    for (Real a = 0.0; a < upperBound; a += period) {
        const Real b = std::min(a + period, upperBound);
        integral += integrator(integrand, a, b);
    }

    const Real put = std::max(0.5 * K + integral / M_PI, 0.0);

    if (generateAdditionalResults_) {
        results_.additionalResults["FourierUpperBound"] = upperBound;
        results_.additionalResults["ExpectedFutureIntegratedVariance"] = EI;
        results_.additionalResults["IntegratedVarianceStrike"] = K;
    }

    // put-call parity on the integrated variance (vero in IvopOneDim)
    const Real value = isCall ? std::max(put + EI - K, 0.0) : put;
    return value / tTotal;
}

void SemiAnalyticalVarianceCapFloorFatoneEngine::calculate() const {

    QL_REQUIRE(!discountingTS_.empty(), "SemiAnalyticalVarianceCapFloorFatoneEngine: empty discounting term structure");
    QL_REQUIRE(isVariance_, "SemiAnalyticalVarianceCapFloorFatoneEngine: only MomentType Variance is supported");
    QL_REQUIRE(arguments_.nakedOption, "SemiAnalyticalVarianceCapFloorFatoneEngine: only naked cap/floor supported");

    const bool hasCap = !close_enough(arguments_.cap, 0.0);
    const bool hasFloor = !close_enough(arguments_.floor, 0.0);
    QL_REQUIRE(hasCap || hasFloor, "SemiAnalyticalVarianceCapFloorFatoneEngine: cap or floor must be non-zero");

    results_.value = 0.0;
    results_.variance = 0.0;

    Date today = Settings::instance().evaluationDate();
    if (today >= arguments_.maturityDate)
        return;

    Calendar jointCal = JointCalendar(arguments_.calendar, index_->fixingCalendar());
    DayCounter dc = ActualActual(ActualActual::ISDA);

    Time tStart = 0.0;           
    Time tau = 0.0;     
    Time tTotal = 0.0;                   
    Real accruedIntegratedVariance = 0.0;
    Real accruedVariance = 0.0;

    if (arguments_.startDate > today) {
        tStart = dc.yearFraction(today, arguments_.startDate);
        tau = dc.yearFraction(arguments_.startDate, arguments_.maturityDate);
        tTotal = tau;
    } else if (arguments_.startDate < today) {
        accruedVariance = calculateAccruedVariance(jointCal);
        const Time tAcc = dc.yearFraction(arguments_.startDate, today);
        accruedIntegratedVariance = accruedVariance * tAcc;
        tau = dc.yearFraction(today, arguments_.maturityDate);
        tTotal = dc.yearFraction(arguments_.startDate, arguments_.maturityDate);
    } else {
        tau = dc.yearFraction(today, arguments_.maturityDate);
        tTotal = tau;
    }

    const Real capLevel = hasCap ? arguments_.cap * arguments_.strike : Null<Real>();
    const Real floorLevel = hasFloor ? arguments_.floor * arguments_.strike : Null<Real>();

    Real capValue = 0.0;
    Real floorValue = 0.0;
    if (hasCap)
        capValue = undiscountedOptionValue(capLevel, true, accruedIntegratedVariance, tStart, tau, tTotal);
    if (hasFloor)
        floorValue = undiscountedOptionValue(floorLevel, false, accruedIntegratedVariance, tStart, tau, tTotal);

    Real undiscounted;
    std::string optionType;
    if (hasCap && hasFloor) {
        undiscounted = floorValue - capValue;
        optionType = "Collar";
    } else if (hasCap) {
        undiscounted = capValue;
        optionType = "Cap";
    } else {
        undiscounted = floorValue;
        optionType = "Floor";
    }
    const DiscountFactor df = discountingTS_->discount(arguments_.maturityDate);
    const Real multiplier = arguments_.position == Position::Long ? 1.0 : -1.0;

    const Real vStart = model_->theta(0.0) + (model_->v0() - model_->theta(0.0)) *
                                                std::exp(-model_->kappa(0.0) * tStart);
    const Real chi = model_->kappa(0.0);
    const Real EI = chi < 1.0e-10 ? vStart * tau
                                  : model_->theta(0.0) * tau +
                                        (vStart - model_->theta(0.0)) * (-std::expm1(-chi * tau)) / chi;
    const Real expectedTotalVariance = (accruedIntegratedVariance + EI) / tTotal;

    results_.variance = expectedTotalVariance;
    results_.value = multiplier * df * arguments_.notional * 10000.0 * undiscounted;

    if (generateAdditionalResults_) {
        results_.additionalResults["OptionType"] = optionType;
        if (hasCap) {
            results_.additionalResults["VarianceLevelCap"] = capLevel;
            results_.additionalResults["UndiscountedCapValue"] = capValue;
        }
        if (hasFloor) {
            results_.additionalResults["VarianceLevelFloor"] = floorLevel;
            results_.additionalResults["UndiscountedFloorValue"] = floorValue;
        }
        results_.additionalResults["UndiscountedOptionValue"] = undiscounted;
        results_.additionalResults["accruedVariance"] = accruedVariance;
        results_.additionalResults["totalVariance"] = expectedTotalVariance;
        results_.additionalResults["MaturityDiscountFactor"] = df;
        results_.additionalResults["VarianceNotional"] = arguments_.notional;
        results_.additionalResults["TimeToStart"] = tStart;
        results_.additionalResults["FutureAccrualTime"] = tau;
        results_.additionalResults["TotalAccrualTime"] = tTotal;
        results_.additionalResults["HestonV0"] = model_->v0();
        results_.additionalResults["HestonTheta"] = model_->theta(0.0);
        results_.additionalResults["HestonKappa"] = model_->kappa(0.0);
        results_.additionalResults["HestonSigma"] = model_->sigma(0.0);
        results_.additionalResults["HestonRho"] = model_->rho(0.0);
    }
}
} // namespace QuantExt
