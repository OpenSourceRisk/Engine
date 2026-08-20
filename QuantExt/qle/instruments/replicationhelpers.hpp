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

#pragma once

#include <qle/cashflows/floatingratefxlinkednotionalcoupon.hpp>
#include <qle/cashflows/indexedcoupon.hpp>
#include <qle/cashflows/scaledcoupon.hpp>

#include <ql/cashflows/capflooredcoupon.hpp>
#include <ql/cashflows/couponpricer.hpp>
#include <ql/cashflows/floatingratecoupon.hpp>
#include <ql/experimental/coupons/strippedcapflooredcoupon.hpp>

#include <algorithm>
#include <cmath>

namespace QuantExt {
namespace detail {

//! Absolute tolerance used when comparing notionals / lower bounds, e.g. to detect an increasing schedule.
constexpr QuantLib::Real replicationTolerance = 2E-2;

inline bool equalWithinTolerance(const QuantLib::Real lhs, const QuantLib::Real rhs) {
    return std::abs(lhs - rhs) < replicationTolerance;
}

inline bool greaterThanTolerance(const QuantLib::Real lhs, const QuantLib::Real rhs) {
    return lhs > rhs + replicationTolerance;
}

inline void rescaleLeg(QuantLib::Leg& leg, const QuantLib::Real amount) {
    std::for_each(leg.begin(), leg.end(), [amount](QuantLib::ext::shared_ptr<QuantLib::CashFlow>& cashflow) {
        if (auto coupon = QuantLib::ext::dynamic_pointer_cast<QuantLib::Coupon>(cashflow))
            cashflow = QuantLib::ext::make_shared<ScaledCoupon>(amount / coupon->nominal(), coupon);
    });
}

inline void rescaleLegProRata(QuantLib::Leg& leg, const QuantLib::Real multiplier) {
    std::for_each(leg.begin(), leg.end(), [multiplier](QuantLib::ext::shared_ptr<QuantLib::CashFlow>& cashflow) {
        if (auto coupon = QuantLib::ext::dynamic_pointer_cast<QuantLib::Coupon>(cashflow))
            cashflow = QuantLib::ext::make_shared<ScaledCoupon>(multiplier, coupon);
    });
}

inline void unregisterWithCouponPricers(QuantLib::Leg& leg) {
    std::for_each(leg.begin(), leg.end(), [](QuantLib::ext::shared_ptr<QuantLib::CashFlow> cashflow) {
        bool foundWrapper;
        do {
            foundWrapper = false;
            if (auto coupon = QuantLib::ext::dynamic_pointer_cast<ScaledCoupon>(cashflow)) {
                cashflow = coupon->underlyingCoupon();
                foundWrapper = true;
            }
            if (auto coupon =
                    QuantLib::ext::dynamic_pointer_cast<FloatingRateFXLinkedNotionalCoupon>(cashflow)) {
                cashflow = coupon->underlying();
                foundWrapper = true;
            }
            if (auto coupon = QuantLib::ext::dynamic_pointer_cast<IndexedCoupon>(cashflow)) {
                cashflow = coupon->underlying();
                foundWrapper = true;
            }
            if (auto coupon = QuantLib::ext::dynamic_pointer_cast<StrippedCappedFlooredCoupon>(cashflow)) {
                coupon->unregisterWith(coupon->pricer());
                cashflow = coupon->underlying();
                foundWrapper = true;
            }
            if (auto coupon = QuantLib::ext::dynamic_pointer_cast<CappedFlooredCoupon>(cashflow)) {
                coupon->unregisterWith(coupon->pricer());
                cashflow = coupon->underlying();
                foundWrapper = true;
            }
        } while (foundWrapper);
        if (auto coupon = QuantLib::ext::dynamic_pointer_cast<QuantLib::FloatingRateCoupon>(cashflow))
            coupon->unregisterWith(coupon->pricer());
    });
}

} // namespace detail
} // namespace QuantExt
