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

#include <qle/cashflows/equitycouponpricer.hpp>

namespace QuantExt {

Rate EquityCouponPricer::swapletRate() {
    //additionalResultCache_.clear();

    // Start fixing shouldn't include dividends as the assumption of continuous dividends means they will have been paid
    // as they accrued in the previous period (or at least at the end when performance is measured).
    Real currentPeriodStartPrice = coupon_->initialPrice();
    Real endFixing = equityCurve_->fixing(coupon_->fixingEndDate(), false, false);
    
    // fx rates at start and end, at start we only convert if the initial price is not already in target ccy
    Real currentPeriodStartFxFixing =
        fxIndex_ && !coupon_->initialPriceIsInTargetCcy() ? fxIndex_->fixing(coupon_->fixingStartDate()) : 1.0;
    Real currentPeriodEndFxFixing = fxIndex_ ? fxIndex_->fixing(coupon_->fixingEndDate()) : 1.0;

    Real dividends = 0.0;

    // Dividends that are already fixed dividends + yield accrued over remaining period.
    // yield accrued = Forward without dividend yield - Forward with dividend yield
    if (returnType_ == EquityReturnType::Total || returnType_ == EquityReturnType::Dividend) {
        // projected dividends from today until the fixing end date
        Real endFixingTotal = equityCurve_->fixing(coupon_->fixingEndDate(), false, true);
        dividends = endFixingTotal - endFixing;
        // subtract projected dividends from today until the fixing start date
        if (coupon_->fixingStartDate() > Settings::instance().evaluationDate()) {
            Real startEquityFixingTotal = equityCurve_->fixing(coupon_->fixingStartDate(), false, true);
            Real startEquityFixing = equityCurve_->fixing(coupon_->fixingStartDate(), false, false);
            coupon_->additionalResults()["startEquityFixingTotal"] = startEquityFixingTotal;
            coupon_->additionalResults()["startEquityFixing"] = startEquityFixing;
            dividends -= (startEquityFixingTotal - startEquityFixing);
        }
        coupon_->additionalResults()["endFixingTotal"] = endFixingTotal;
        Real forecastDividends = dividends;
        // add historical dividends
        Real pastDividends =
            equityCurve_->dividendsBetweenDates(coupon_->fixingStartDate(), coupon_->fixingEndDate());
        dividends += pastDividends;
        coupon_->additionalResults()["pastDividends"] = pastDividends;
        coupon_->additionalResults()["forecastDividends"] = forecastDividends;
    }

    if (coupon_->fixingEndDate() > Settings::instance().evaluationDate() && !equityVolatility_.empty() &&
        !fxVolatility_.empty() && !correlation_.empty()) {

        // Quanto Convexity adjustment for start price
        if (coupon_->fixingStartDate() > Settings::instance().evaluationDate()) {
            Real sigmaEqStart =
                equityVolatility_->blackVol(coupon_->fixingStartDate(), currentPeriodStartPrice);
            Real sigmaFxStart =
                fxVolatility_->blackVol(coupon_->fixingStartDate(), currentPeriodStartFxFixing);
            Real rhoStart = correlation_->correlation(coupon_->fixingStartDate());
            Real startConvexityAdjustment =
                std::exp(sigmaEqStart * sigmaFxStart * rhoStart *
                         equityCurve_->equityForecastCurve()->dayCounter().yearFraction(
                             Settings::instance().evaluationDate(), coupon_->fixingStartDate()));
            currentPeriodStartPrice *= startConvexityAdjustment;
        }

        // Quanto Convexity adjustment for end price
        Real sigmaEq = equityVolatility_->blackVol(coupon_->fixingEndDate(), endFixing);
        Real sigmaFx =
            fxVolatility_->blackVol(coupon_->fixingEndDate(), currentPeriodEndFxFixing);
        Real rho = correlation_->correlation(coupon_->fixingEndDate());
        Real convexityAdjustment = std::exp(sigmaEq * sigmaFx * rho *
                                            equityCurve_->equityForecastCurve()->dayCounter().yearFraction(
                                                Settings::instance().evaluationDate(), coupon_->fixingEndDate()));
        coupon_->additionalResults()["equityVolatility"] = sigmaEq;
        coupon_->additionalResults()["fxVolatility"] = sigmaFx;
        coupon_->additionalResults()["equityFxCorrelation"] = rho;
        coupon_->additionalResults()["convexityAdjustment"] = convexityAdjustment;
        endFixing *= convexityAdjustment;
    }

    coupon_->additionalResults()["currentPeriodStartPrice"] = currentPeriodStartPrice;
    coupon_->additionalResults()["endEquityFixing"] = endFixing;
    coupon_->additionalResults()["currentPeriodStartFxFixing"] = currentPeriodStartFxFixing;
    coupon_->additionalResults()["currentPeriodEndFxFixing"] = currentPeriodEndFxFixing;
    coupon_->additionalResults()["dividendFactor"] = dividendFactor_;

    if (returnType_ == EquityReturnType::Dividend)
        return dividends;
    else if (currentPeriodStartPrice == 0)
        return (endFixing + dividends * dividendFactor_) * currentPeriodEndFxFixing;
    else if (returnType_ == EquityReturnType::Absolute)
        return ((endFixing + dividends * dividendFactor_) * currentPeriodEndFxFixing -
                currentPeriodStartPrice * currentPeriodStartFxFixing);
    else
        return ((endFixing + dividends * dividendFactor_) * currentPeriodEndFxFixing -
                currentPeriodStartPrice * currentPeriodStartFxFixing) /
               (currentPeriodStartPrice * currentPeriodStartFxFixing);
}

void EquityCouponPricer::initialize(const EquityCoupon& coupon) {

    coupon_ = &coupon;

    equityCurve_ = QuantLib::ext::dynamic_pointer_cast<QuantExt::EquityIndex2>(coupon.equityCurve());
    fxIndex_ = QuantLib::ext::dynamic_pointer_cast<FxIndex>(coupon.fxIndex());
    returnType_ = coupon.returnType();
    dividendFactor_ = coupon.dividendFactor();
}

void EquityCouponPricer::setEquityVolatility(const Handle<BlackVolTermStructure>& equityVol) {
    equityVolatility_ = equityVol;
    registerWith(equityVolatility_);
    update();
}

void EquityCouponPricer::setFxVolatility(const Handle<BlackVolTermStructure>& fxVol) {
    fxVolatility_ = fxVol;
    registerWith(fxVolatility_);
    update();
}

void EquityCouponPricer::setCorrelation(const Handle<QuantExt::CorrelationTermStructure>& correlation) {
    correlation_ = correlation;
    registerWith(correlation_);
    update();
}

} // namespace QuantExt
