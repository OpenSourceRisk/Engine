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

    // set up calendar combining holidays form index and instrument
    Calendar jointCal = JointCalendar(arguments_.calendar, index_->fixingCalendar());

    // Variance is defined here as the annualised volatility squared.
    Real variance = 0;
    if (arguments_.startDate > today) {
        // This calculation uses the (time-weighted) additivity of variance to calculate the result.
        Real tsTime = jointCal.businessDaysBetween(today, arguments_.startDate, true, true);
        Real teTime = jointCal.businessDaysBetween(today, arguments_.maturityDate, false, true);
        Real fwdTime =
            jointCal.businessDaysBetween(arguments_.startDate, arguments_.maturityDate, true, true);
        variance = (calculateFutureVariance(arguments_.maturityDate) * teTime -
                    calculateFutureVariance(arguments_.startDate) * tsTime) /
                   fwdTime;
        if (generateAdditionalResults_) {
            results_.additionalResults["accruedVariance"] = 0;
            results_.additionalResults["futureVariance"] = variance;
        }
    } else if (arguments_.startDate == today) {
        // The only time the QL price works
        variance = calculateFutureVariance(arguments_.maturityDate);
        if (generateAdditionalResults_) {
            results_.additionalResults["accruedVariance"] = 0;
            results_.additionalResults["futureVariance"] = variance;
        }
    } else {
        // Get weighted average of Future and Realised variancies.
        Real accVar = calculateAccruedVariance(jointCal);
        Real futVar = calculateFutureVariance(arguments_.maturityDate);
        if (generateAdditionalResults_) {
            results_.additionalResults["accruedVariance"] = accVar;
            results_.additionalResults["futureVariance"] = futVar;
        }
        Real totalTime = jointCal.businessDaysBetween(arguments_.startDate, arguments_.maturityDate, true, true);
        Real accTime = jointCal.businessDaysBetween(arguments_.startDate, today, true, true);
        Real futTime = jointCal.businessDaysBetween(today, arguments_.maturityDate, false, true);
        variance = (accVar * accTime / totalTime) + (futVar * futTime / totalTime);
    }

    results_.additionalResults["totalVariance"] = variance;

    DiscountFactor df = discountingTS_->discount(arguments_.maturityDate);
    Real multiplier = arguments_.position == Position::Long ? 1.0 : -1.0;
    Real volStrike = std::sqrt(arguments_.strike);

    if (arguments_.isVariance) {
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
