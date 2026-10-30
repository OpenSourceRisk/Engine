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

#include <ql/math/comparison.hpp>
#include <ql/math/integrals/gausslobattointegral.hpp>
#include <ql/mathconstants.hpp>
#include <ql/time/calendars/jointcalendar.hpp>
#include <ql/time/daycounters/actualactual.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <string>

namespace QuantExt {
using namespace QuantLib;

AnalyticalHestonVarianceSwapEngine::AnalyticalHestonVarianceSwapEngine(const QuantLib::ext::shared_ptr<Index>& index,
                                                                       const Handle<GenericHestonModel>& model,
                                                                       const Handle<YieldTermStructure>& discountingTS,
                                                                       const bool staticTodaysSpot,
                                                                       const bool generateAdditionalResults,
                                                                       const HestonVarianceOptionSettings& settings)
    : VarianceSwapBaseEngine(index, discountingTS, staticTodaysSpot, generateAdditionalResults), model_(model),
      settings_(settings) {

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

Real AnalyticalHestonVarianceSwapEngine::calculateConvexityAdjustment(const Real variance) const {

    Date today = Settings::instance().evaluationDate();
    if (today >= arguments_.maturityDate)
        return 0.0;

    Calendar jointCal = JointCalendar(arguments_.calendar, index_->fixingCalendar());
    DayCounter dc = ActualActual(ActualActual::ISDA);

    // constant Heston parameters
    const Real v0 = model_->v0(); // sigma_0^2
    const Real kappa = model_->kappa(0.0);
    const Real theta = model_->theta(0.0); // theta^2
    const Real sigma = model_->sigma(0.0);
    if (sigma < 1.0e-12)
        return 0.0;

    const Real tFuture = dc.yearFraction(today, arguments_.maturityDate);

    // t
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
    // if the start date equal to the valuation date, the formula matches equation 14 (with additional /T term for
    // annualisation) in the paper. For a forward window the future part is measured over [tStart, tStart+tFwd];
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

    GaussLobattoIntegral integrator(100000, 1.0e-8);
    const Real integral = integrator(g, 1.0e-12, Umax) + 1.0 / Umax;
    const Real fairVolatility = integral / std::sqrt(M_PI);

    if (generateAdditionalResults_) {
        results_.additionalResults["FairVolatility"] = fairVolatility;
        results_.additionalResults["FairVariance"] = EVtotal;
        results_.additionalResults["HestonV0"] = v0;
        results_.additionalResults["HestonTheta"] = theta;
        results_.additionalResults["HestonKappa"] = kappa;
        results_.additionalResults["HestonSigma"] = model_->sigma(0.0);
        results_.additionalResults["HestonRho"] = model_->rho(0.0);
        results_.additionalResults["TailUpperCutoff"] = Umax;
    }

    return fairVolatility - std::sqrt(variance);
}

std::complex<Real> AnalyticalHestonVarianceSwapEngine::integratedVarianceCharacteristicFunction(Real xi, Time tStart,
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

Real AnalyticalHestonVarianceSwapEngine::undiscountedOptionValue(Real level, bool isCall,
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
    const Real EI = chi < 1.0e-10 ? vStart * tau : theta * tau + (vStart - theta) * (-std::expm1(-chi * tau)) / chi;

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
        return std::real(integratedVarianceCharacteristicFunction(xi, tStart, tau) * (std::exp(u * K) - 1.0) / (u * u));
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

} // namespace QuantExt
