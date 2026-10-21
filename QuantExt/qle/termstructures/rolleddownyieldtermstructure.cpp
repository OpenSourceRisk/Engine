/*
 Copyright (C) 2026 AcadiaSoft Inc.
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

#include <qle/termstructures/rolleddownyieldtermstructure.hpp>
#include <ql/time/calendars/nullcalendar.hpp>

namespace QuantExt {

using namespace QuantLib;

RolledDownYieldTermStructure::RolledDownYieldTermStructure(Handle<YieldTermStructure> fullYtsh,
    Handle<YieldTermStructure> flattenedYtsh, YieldCurveRollDown rollDown)
    : YieldTermStructure(0, fullYtsh->calendar().empty() ? NullCalendar() : fullYtsh->calendar(),
        fullYtsh->dayCounter()),
      fullYtsh_(std::move(fullYtsh)), flattenedYtsh_(std::move(flattenedYtsh)), rollDown_(rollDown) {
    registerWith(fullYtsh_);
    registerWith(flattenedYtsh_);
}

Date RolledDownYieldTermStructure::maxDate() const {
    if (referenceDate() == fullYtsh_->referenceDate())
        return fullYtsh_->maxDate();
    else
        return flattenedYtsh_->maxDate();
}

void RolledDownYieldTermStructure::deepUpdate() {
    fullYtsh_->update();
    flattenedYtsh_->update();
    update();
}

DiscountFactor RolledDownYieldTermStructure::discountImpl(Time t) const {

    if (referenceDate() == fullYtsh_->referenceDate())
        return fullYtsh_->discount(t);

    if (rollDown_ == YieldCurveRollDown::ForwardForward) {
        Time t0 = flattenedYtsh_->timeFromReference(referenceDate());
        return flattenedYtsh_->discount(t + t0) / flattenedYtsh_->discount(t0);
    }

    if (rollDown_ == YieldCurveRollDown::ConstantDiscounts)
        return flattenedYtsh_->discount(t);

    QL_FAIL("RolledDownYieldTermStructure: yield curve rolldown not handled, internal error.");
}

} // namespace QuantExt
