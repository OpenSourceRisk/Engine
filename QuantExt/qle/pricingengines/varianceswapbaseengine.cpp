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

/*! \file qle/pricingengines/varianceswapbaseengine.cpp
    \brief variance swap base engine
    \ingroup engines
*/

#include <qle/pricingengines/varianceswapbaseengine.hpp>

#include <qle/indexes/equityindex.hpp>

#include <ql/time/calendars/jointcalendar.hpp>
#include <ql/math/comparison.hpp>
#include <ql/time/daycounters/actualactual.hpp>

namespace QuantExt {
using namespace QuantLib;

VarianceSwapBaseEngine::VarianceSwapBaseEngine(const QuantLib::ext::shared_ptr<Index>& index,
                                               const Handle<YieldTermStructure>& discountingTS,
                                               const bool staticTodaysSpot, const bool generateAdditionalResults)
    : index_(index), discountingTS_(discountingTS), staticTodaysSpot_(staticTodaysSpot),
      generateAdditionalResults_(generateAdditionalResults) {

    QL_REQUIRE(index_, "VarianceSwapBaseEngine: index not present.");

    registerWith(index_);
    registerWith(discountingTS_);
}

void VarianceSwapBaseEngine::calculate() const {

    QL_REQUIRE(!discountingTS_.empty(), "Empty discounting term structure handle");

    results_.value = 0.0;

    Date today = QuantLib::Settings::instance().evaluationDate();

    if (today >= arguments_.maturityDate)
        return;

    // set up calendar combining holidays form index
    Calendar jointCal = JointCalendar(arguments_.calendar, index_->fixingCalendar());

    const bool hasCap = !close_enough(arguments_.cap, 0.0);
    const bool hasFloor = !close_enough(arguments_.floor, 0.0);
    const bool hasCapFloor = hasCap || hasFloor;

    QL_REQUIRE(!hasCapFloor || arguments_.isVariance,
               "VarianceSwapBaseEngine: capfloor is only supported for MomentType Variance");

    const DayCounter dc = ActualActual(ActualActual::ISDA);
    const Time tStart = arguments_.startDate > today ? dc.yearFraction(today, arguments_.startDate) : 0.0;
    const Time tMat = dc.yearFraction(today, arguments_.maturityDate);
    const Time tau = tMat - tStart;
    const Time tTotal = dc.yearFraction(arguments_.startDate, arguments_.maturityDate);
    QL_REQUIRE(tau > 0.0 && tTotal > 0.0, "VarianceSwapBaseEngine: accrual period must be positive");

    const Real accruedVariance = arguments_.startDate < today ? calculateAccruedVariance(jointCal) : 0.0;
    const Real accruedIntegratedVariance =
        arguments_.startDate < today ? accruedVariance * dc.yearFraction(arguments_.startDate, today) : 0.0;

    // expected future integrated variance over [max(start, today), maturity]
    Real EI = calculateFutureVariance(arguments_.maturityDate) * tMat;
    if (tStart > 0.0)
        EI -= calculateFutureVariance(arguments_.startDate) * tStart;

    QL_REQUIRE(EI >= 0.0, "VarianceSwapBaseEngine: negative expected future integrated variance (" << EI << ")");

    // Variance is defined here as the annualised volatility squared.
    const Real variance = (accruedIntegratedVariance + EI) / tTotal;

    if (generateAdditionalResults_) {
        results_.additionalResults["accruedVariance"] = accruedVariance;
        results_.additionalResults["futureVariance"] = EI / tau;
        results_.additionalResults["totalVariance"] = variance;
    }

    DiscountFactor df = discountingTS_->discount(arguments_.maturityDate);
    Real multiplier = arguments_.position == Position::Long ? 1.0 : -1.0;
    Real volStrike = std::sqrt(arguments_.strike);

    if (hasCapFloor) {
        const Real capLevel = hasCap ? arguments_.cap * arguments_.strike : Null<Real>();
        const Real floorLevel = hasFloor ? arguments_.floor * arguments_.strike : Null<Real>();
        const Real capValue =
            hasCap ? undiscountedOptionValue(capLevel, true, accruedIntegratedVariance, tStart, tau, tTotal) : 0.0;
        const Real floorValue =
            hasFloor ? undiscountedOptionValue(floorLevel, false, accruedIntegratedVariance, tStart, tau, tTotal)
                     : 0.0;

        Real undiscounted;
        std::string optionType;
        if (arguments_.nakedOption) {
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
        } else {
            // min(max(RV, F), C) - K = (RV - K) - (RV - C)^+ + (F - RV)^+
            undiscounted = (variance - arguments_.strike) - capValue + floorValue;
            optionType = "CappedFlooredSwap";
        }

        results_.variance = variance;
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
            results_.additionalResults["TimeToStart"] = tStart;
            results_.additionalResults["FutureAccrualTime"] = tau;
            results_.additionalResults["TotalAccrualTime"] = tTotal;
        }
    } else if (arguments_.isVariance) {
        results_.variance = variance;
        results_.value = multiplier * df * arguments_.notional * 10000.0 *
                         (variance - arguments_.strike); // factor of 10000 to convert vols to market quotes
    } else {
        const Real fairVolatility = std::sqrt(variance) + calculateConvexityAdjustment(variance);
        results_.variance = fairVolatility * fairVolatility;
        results_.value = multiplier * df * arguments_.notional * 100.0 * (fairVolatility - volStrike);
    }

    if (generateAdditionalResults_) {
        results_.additionalResults["MaturityDiscountFactor"] = df;
        results_.additionalResults["VarianceNotional"] = arguments_.notional;
        results_.additionalResults["VarianceStrike"] = arguments_.strike;
        results_.additionalResults["VolatilityStrike"] = volStrike;
        results_.additionalResults["VegaNotional"] = arguments_.notional * 2 * 100 * volStrike;
    }
}

Real VarianceSwapBaseEngine::calculateAccruedVariance(const Calendar& jointCal) const {
    // return annualised accrued variance
    // Calculate historical variance from arguments_.startDate to today
    Date today = QuantLib::Settings::instance().evaluationDate();

    std::map<Date, Real> dividends;
    if (arguments_.addPastDividends) {
        if (auto eqIndex = QuantLib::ext::dynamic_pointer_cast<EquityIndex2>(index_)) {
            auto divs = eqIndex->dividendFixings();
            for (const auto& d : divs)
                dividends[d.exDate] = d.rate;
        }
    }

    Real variance = 0.0;
    Size counter = 0;
    Date firstDate = jointCal.adjust(arguments_.startDate);
    Real last = index_->fixing(firstDate);
    QL_REQUIRE(last != Null<Real>(),
               "No fixing for " << index_->name() << " on date " << firstDate
                                << ". This is required for fixing the return on the first day of the variance swap.");

    for (Date d = jointCal.advance(firstDate, 1, Days); d < today;
         d = jointCal.advance(d, 1, Days)) {
        Real price = index_->fixing(d);
        QL_REQUIRE(price != Null<Real>(), "No fixing for " << index_->name() << " on date " << d);
        QL_REQUIRE(price > 0.0, "Fixing for " << index_->name() << " on date " << d << " must be greater than zero.");
        // Add historical dividend payment back to price
        Real dividend = dividends[d] != Null<Real>() ? dividends[d] : 0;
        Real move = log((price + dividend) / last);
        variance += move * move;
        counter++;
        last = price;
    }

    // Now do final move. Yesterday is a fixing, todays price is in equityPrice_
    Real dividend = dividends[today] != Null<Real>() ? dividends[today] : 0;
    Real x0 = staticTodaysSpot_ && cachedTodaysSpot_ != Null<Real>() ? cachedTodaysSpot_ : todaysSpot();
    Real lastMove = log((x0 + dividend) / last);
    variance += lastMove * lastMove;
    counter++;

    // cache todays spot if this switch is active
    if (staticTodaysSpot_)
        cachedTodaysSpot_ = x0;

    // Annualize
    Size days = 252; // FIXME: maybe get days from calendar?
    return days * variance / counter;
}

Real VarianceSwapBaseEngine::calculateConvexityAdjustment(const Real variance) const { return 0.0; }

Real VarianceSwapBaseEngine::undiscountedOptionValue(Real level, bool isCall, Real accruedIntegratedVariance,
                                                     Time tStart, Time tau, Time tTotal) const {
    QL_FAIL("VarianceSwapBaseEngine::undiscountedOptionValue(): unsupported, variance capfloor pricing is not "
            "supported by this variance swap engine");
}

} // namespace QuantExt
