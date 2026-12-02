/*
 Copyright (C) 2020 Quaternion Risk Management Ltd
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

#include <qle/termstructures/spreadeddiscountcurve.hpp>
#include <qle/termstructures/rolleddownyieldtermstructure.hpp>

#include <ql/math/interpolations/loginterpolation.hpp>

#include <ql/time/calendars/nullcalendar.hpp>

namespace QuantExt {

using namespace QuantLib;

SpreadedDiscountCurve::SpreadedDiscountCurve(const Handle<YieldTermStructure>& referenceCurve,
                                             const std::vector<Time>& times, const std::vector<Handle<Quote>>& quotes,
                                             const Interpolation interpolation, const Extrapolation extrapolation,
                                             const YieldCurveRollDown yieldCurveRollDown)
    : YieldTermStructure(0, !referenceCurve->calendar().empty() ? referenceCurve->calendar() : NullCalendar(),
                         referenceCurve->dayCounter()),
      referenceCurve_(referenceCurve), times_(times), quotes_(quotes), interpolation_(interpolation),
      extrapolation_(extrapolation), yieldCurveRollDown_(yieldCurveRollDown), data_(times_.size(), 1.0) {
    QL_REQUIRE(times_.size() > 1, "SpreadedDiscountCurve: at least two times required");
    QL_REQUIRE(times_.size() == quotes.size(), "SpreadedDiscountCurve: size of time and quote vectors do not match");
    QL_REQUIRE(times_[0] == 0.0, "SpreadedDiscountCurve: first time must be 0, got " << times_[0]);
    for (Size i = 0; i < quotes.size(); ++i) {
        registerWith(quotes_[i]);
    }
    if (interpolation_ == Interpolation::logLinear) {
        dataInterpolation_ = QuantLib::ext::make_shared<LogLinearInterpolation>(times_.begin(), times_.end(), data_.begin());
    } else if (interpolation_ == Interpolation::logCubic) {
        dataInterpolation_ = QuantLib::ext::make_shared<LogCubicInterpolation>(
            times_.begin(), times_.end(), data_.begin(), CubicInterpolation::Spline, true,
            CubicInterpolation::SecondDerivative, 0.0, CubicInterpolation::SecondDerivative, 0.0);
    } else {
        dataInterpolation_ = QuantLib::ext::make_shared<LinearInterpolation>(times_.begin(), times_.end(), data_.begin());
    }
    dataInterpolation_->enableExtrapolation();
    registerWith(referenceCurve_);
}

Date SpreadedDiscountCurve::maxDate() const { return referenceCurve_->maxDate(); }

void SpreadedDiscountCurve::update() {
    LazyObject::update();
    TermStructure::update();
}

void SpreadedDiscountCurve::performCalculations() const {

    for (Size i = 0; i < times_.size(); ++i) {
        QL_REQUIRE(!quotes_[i].empty(), "SpreadedDiscountCurve: quote at index " << i << " is empty");
        data_[i] = quotes_[i]->value();
        QL_REQUIRE(data_[i] > 0, "SpreadedDiscountCurve: invalid value " << data_[i] << " at index " << i);
    }
    if (interpolation_ == Interpolation::linearZero) {
        for (Size i = 0; i < times_.size(); ++i) {
            data_[i] = -std::log(data_[std::max<Size>(i, 1)]) / times_[std::max<Size>(i, 1)];
        }
    }
    dataInterpolation_->update();
}

DiscountFactor SpreadedDiscountCurve::getDiscount(Time t, bool includeSpread) const {
    calculate();

    DiscountFactor refDf;
    if (referenceDate() == referenceCurve_->referenceDate()) {
        refDf = referenceCurve_->discount(t);
    } else {
        if (yieldCurveRollDown_ == YieldCurveRollDown::ConstantDiscounts) {
            refDf = referenceCurve_->discount(t);
        } else if (yieldCurveRollDown_ == YieldCurveRollDown::ForwardForward) {
            Time t0 = referenceCurve_->timeFromReference(referenceDate());
            refDf = referenceCurve_->discount(t + t0) / referenceCurve_->discount(t0);
        } else {
            QL_FAIL("SpreadedDiscountCurve::getDiscount(): yield curve rolldown not handled, internal error.");
        }
    }

    if (!includeSpread)
        return refDf;

    Time tMax = this->times_.back();
    DiscountFactor df;
    if (t <= tMax) {
        Real tmp = (*dataInterpolation_)(t, true);
        if (interpolation_ == Interpolation::linearZero)
            df = refDf * std::exp(-tmp * t);
        else
            df = refDf * tmp;
    } else {
        DiscountFactor dMax =
            interpolation_ == Interpolation::linearZero ? std::exp(-this->data_.back() * tMax) : this->data_.back();
        if (extrapolation_ == Extrapolation::flatFwd) {
            Rate instFwdMax = -(*dataInterpolation_).derivative(tMax) / dMax;
            df = refDf * dMax * std::exp(-instFwdMax * (t - tMax));
        } else {
            df = refDf * std::pow(dMax, t / tMax);
        }
    }

    // Curve algebra bases are evaluated at the requested time.
    for (Size j = 0; j < bases_.size(); ++j) {
        if (bases_[j].empty())
            continue;

        // If we have a spreaded discount curve.
        if (auto c = ext::dynamic_pointer_cast<SpreadedDiscountCurve>(*bases_[j])) {
            df *= std::pow(c->discount(t) / c->discountWithoutSpread(t), multiplier_[j]);
            continue;
        }

        // If we have a rolled down yield term structure.
        // This is solely to support curve algebra during sensitivity analysis where a target curve may be a curve
        // built from par rates and hence is wrapped in a RolledDownYieldTermStructure. In the absence of bumps,
        // `fullYtsh` and `flattenedYtsh` are identical. With par quote bumps, `fullYtsh` will react whereas
        // `flattenedYtsh` will not. The code below is not appropriate if quotes are bumped and at the same time the
        // reference date is moved forward. However, I don't believe this is a use case i.e. we either bump quotes on
        // the current reference date or we move the reference date forward without bumping quotes to calculate theta.
        if (auto c = ext::dynamic_pointer_cast<RolledDownYieldTermStructure>(*bases_[j])) {
            const auto& fullYtsh = c->fullYtsh();
            const auto& flattenedYtsh = c->flattenedYtsh();
            if (referenceDate() == fullYtsh->referenceDate()) {
                df *= std::pow(fullYtsh->discount(t) / flattenedYtsh->discount(t), multiplier_[j]);
            }
            continue;
        }

        // Base curve is not supported.
        QL_FAIL("SpreadedDiscountCurve::getDiscount(): only SpreadedDiscountCurve and RolledDownYieldTermStructure "
            "are allowed as base curves.");
    }

    return df;
}

DiscountFactor SpreadedDiscountCurve::discountImpl(Time t) const { return getDiscount(t, true); }
Real SpreadedDiscountCurve::discountWithoutSpread(Time t) const { return getDiscount(t, false); }

void SpreadedDiscountCurve::makeThisCurveSpreaded(const std::vector<Handle<YieldTermStructure>>& bases,
                                                  const std::vector<double>& multiplier) {
    for (auto const& b : bases_)
        unregisterWith(b);
    bases_ = bases;
    multiplier_ = multiplier;
    QL_REQUIRE(bases_.size() == multiplier_.size(), "SpreadedDiscountCurve::makeThisCurveSpreaded(): bases size ("
                                                        << bases_.size() << ") does not match multiplier size ("
                                                        << multiplier_.size() << ")");
    for (auto const& b : bases_)
        registerWith(b);
    update();
}

} // namespace QuantExt
