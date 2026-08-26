/*
 Copyright (C) 2026 AcadiaSoft, Inc.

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

#include <qle/instruments/partialbermudanreplication.hpp>

#include <qle/instruments/replicationhelpers.hpp>

#include <ql/cashflows/coupon.hpp>
#include <ql/exercise.hpp>

#include <algorithm>
#include <iterator>

using namespace QuantLib;

namespace QuantExt {

std::vector<ext::shared_ptr<MultiLegOption>> generatePartialBermudanReplication(
    const std::vector<Leg>& legs, const std::vector<bool>& payer, const std::vector<Currency>& currency,
    const std::vector<Real>& lowerNotionalBounds, const std::vector<Date>& lowerNotionalBoundStartDates,
    const std::vector<Date>& exerciseDates, const Real initialNotionalOverride) {

    QL_REQUIRE(legs.size() == payer.size(),
               "generatePartialBermudanReplication(): legs (" << legs.size() << ") inconsistent with payer ("
                                                               << payer.size() << ")");
    QL_REQUIRE(legs.size() == currency.size(),
               "generatePartialBermudanReplication(): legs (" << legs.size() << ") inconsistent with currency ("
                                                               << currency.size() << ")");
    QL_REQUIRE(lowerNotionalBounds.size() == lowerNotionalBoundStartDates.size(),
               "generatePartialBermudanReplication(): lowerNotionalBounds (" << lowerNotionalBounds.size()
                                                                               << ") inconsistent with start dates ("
                                                                               << lowerNotionalBoundStartDates.size()
                                                                               << ")");

    if (legs.empty() || lowerNotionalBounds.empty())
        return {};

    QL_REQUIRE(!exerciseDates.empty(), "generatePartialBermudanReplication(): exercise dates are empty");

    for (Size i = 1; i < exerciseDates.size(); ++i) {
        QL_REQUIRE(exerciseDates[i] >= exerciseDates[i - 1],
                   "generatePartialBermudanReplication(): exercise dates are not sorted at index " << i);
    }
    for (Size i = 0; i < lowerNotionalBoundStartDates.size(); ++i) {
        QL_REQUIRE(lowerNotionalBoundStartDates[i] != Date(),
                   "generatePartialBermudanReplication(): lower bound start date is null at index " << i);
        if (i > 0) {
            QL_REQUIRE(lowerNotionalBoundStartDates[i] >= lowerNotionalBoundStartDates[i - 1],
                       "generatePartialBermudanReplication(): lower bound start dates are not sorted at index " << i);
        }
    }

    Real initialNotional = initialNotionalOverride;
    if (initialNotional == Null<Real>()) {
        Date initialNotionalDate = Date::maxDate();
        for (const auto& leg : legs) {
            for (const auto& cashflow : leg) {
                if (auto coupon = ext::dynamic_pointer_cast<Coupon>(cashflow)) {
                    if (coupon->accrualStartDate() < initialNotionalDate) {
                        initialNotionalDate = coupon->accrualStartDate();
                        initialNotional = coupon->nominal();
                    }
                }
            }
        }
    }
    QL_REQUIRE(initialNotional != Null<Real>(),
               "generatePartialBermudanReplication(): no coupon found to determine the initial notional");
    QL_REQUIRE(initialNotional > 0.0,
               "generatePartialBermudanReplication(): initial notional must be positive");

    std::vector<ext::shared_ptr<MultiLegOption>> basket;
    Real previousBound = initialNotional;
    for (Size i = 0; i < lowerNotionalBounds.size(); ++i) {
        const Real bound = lowerNotionalBounds[i];
        QL_REQUIRE(!detail::greaterThanTolerance(bound, previousBound),
                   "generatePartialBermudanReplication(): increasing lower bound at index " << i << " ("
                                                                                              << bound << " > "
                                                                                              << previousBound << ")");

        const Real amount = previousBound - bound;
        previousBound = bound;
        if (detail::equalWithinTolerance(amount, 0.0))
            continue;

        auto exerciseIt =
            std::upper_bound(exerciseDates.begin(), exerciseDates.end(), lowerNotionalBoundStartDates[i]);
        QL_REQUIRE(exerciseIt != exerciseDates.begin(),
                   "generatePartialBermudanReplication(): no exercise date on or before lower bound index " << i);
        const auto exerciseStart = std::prev(exerciseIt);
        std::vector<Date> basketExerciseDates(exerciseStart, exerciseDates.end());

        std::vector<Leg> basketLegs;
        basketLegs.reserve(legs.size());
        for (const auto& leg : legs) {
            Leg basketLeg = leg;
            detail::unregisterWithCouponPricers(basketLeg);
            detail::rescaleLegProRata(basketLeg, amount / initialNotional);
            basketLegs.push_back(basketLeg);
        }

        basket.push_back(ext::make_shared<MultiLegOption>(
            basketLegs, payer, currency, ext::make_shared<BermudanExercise>(basketExerciseDates)));
    }

    return basket;
}

} // namespace QuantExt
