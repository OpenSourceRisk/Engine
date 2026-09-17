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

#include <qle/termstructures/dynamicstype.hpp>
#include <qle/termstructures/spreadedblackvolatilitysurfacemoneyness.hpp>

#include <ql/math/interpolations/bilinearinterpolation.hpp>
#include <ql/math/interpolations/flatextrapolation2d.hpp>
#include <ql/math/interpolations/linearinterpolation.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/termstructures/yield/forwardcurve.hpp>
#include <ql/utilities/dataformatters.hpp>
#include <ql/time/calendars/nullcalendar.hpp>

#include <boost/make_shared.hpp>

using namespace std;

namespace QuantExt {

SpreadedBlackVolatilitySurfaceMoneyness::SpreadedBlackVolatilitySurfaceMoneyness(
    const Handle<BlackVolTermStructure>& referenceVol, const Handle<Quote>& movingSpot, const std::vector<Time>& times,
    const std::vector<Real>& moneyness, const std::vector<std::vector<Handle<Quote>>>& volSpreads,
    const Handle<Quote>& stickySpot, const Handle<YieldTermStructure>& stickyDividendTs,
    const Handle<YieldTermStructure>& stickyRiskFreeTs, const Handle<YieldTermStructure>& movingDividendTs,
    const Handle<YieldTermStructure>& movingRiskFreeTs, bool stickyStrike, ReactionToTimeDecay decayMode,
    YieldCurveRollDown yieldCurveRollDown)
    : BlackVolatilityTermStructure(0, !referenceVol->calendar().empty() ? referenceVol->calendar() : NullCalendar(),
                                   referenceVol->businessDayConvention(), referenceVol->dayCounter(),
                                   referenceVol->volType(), referenceVol->shift()),
      referenceVol_(referenceVol), movingSpot_(movingSpot), times_(times), moneyness_(moneyness),
      volSpreads_(volSpreads), stickySpot_(stickySpot), stickyDividendTs_(stickyDividendTs),
      stickyRiskFreeTs_(stickyRiskFreeTs), movingDividendTs_(movingDividendTs), movingRiskFreeTs_(movingRiskFreeTs),
      stickyStrike_(stickyStrike), decayMode_(decayMode), yieldCurveRollDown_(yieldCurveRollDown), usePriceTermStructure_(false) {

    // register with observables
    registerWith(movingSpot_);
    registerWith(stickySpot_);
    registerWith(stickyDividendTs_);
    registerWith(stickyRiskFreeTs_);
    registerWith(movingDividendTs_);
    registerWith(movingRiskFreeTs_);

    init();
}

void SpreadedBlackVolatilitySurfaceMoneyness::init() {
    registerWith(referenceVol_);
    for (auto const& v : volSpreads_)
        for (auto const& s : v)
            registerWith(s);

    

    // check our preconditions on the inputs

    QL_REQUIRE(!times_.empty(), "no times given");
    QL_REQUIRE(!moneyness_.empty(), "no moneyness values given");
    QL_REQUIRE(moneyness_.size() == volSpreads_.size(), "mismatch between moneyness vector and vol matrix rows");

    for (auto const& v : volSpreads_) {
        QL_REQUIRE(times_.size() == v.size(), "mismatch between times vector and vol matrix columns");
    }

    for (Size j = 1; j < times_.size(); ++j) {
        QL_REQUIRE(times_[j] > times_[j - 1], "Times must be sorted and unique but found that the "
                                                  << io::ordinal(j) << " time, " << times_[j]
                                                  << ", is not greater than the " << io::ordinal(j - 1) << " time, "
                                                  << times_[j - 1] << ".");
    }

    // add an artificial time if there is only one to make the interpolation work

    if (times_.size() == 1) {
        times_.push_back(times_.back() + 1.0);
        for (auto& v : volSpreads_)
            v.push_back(v.back());
    }

    // add an artificial moneyness if there is only one to make the interpolation work

    if (moneyness_.size() == 1) {
        moneyness_.push_back(moneyness_.back() + 1.0);
        volSpreads_.push_back(volSpreads_.back());
    }

    // create data matrix used for interpolation and the interpolation object

    data_ = Matrix(moneyness_.size(), times_.size(), 0.0);
    volSpreadSurface_ = FlatExtrapolator2D(QuantLib::ext::make_shared<BilinearInterpolation>(
        times_.begin(), times_.end(), moneyness_.begin(), moneyness_.end(), data_));
    volSpreadSurface_.enableExtrapolation();
}

SpreadedBlackVolatilitySurfaceMoneyness::SpreadedBlackVolatilitySurfaceMoneyness(
    const Handle<BlackVolTermStructure>& referenceVol, const std::vector<Time>& times,
    const std::vector<Real>& moneyness, const std::vector<std::vector<Handle<Quote>>>& volSpreads,
    const Handle<PriceTermStructure>& stickyPriceTs, const Handle<PriceTermStructure>& movingPriceTs, bool stickyStrike,
    ReactionToTimeDecay decayMode, YieldCurveRollDown yieldCurveRollDown)
    : BlackVolatilityTermStructure(0, !referenceVol->calendar().empty() ? referenceVol->calendar() : NullCalendar(),
                                   referenceVol->businessDayConvention(), referenceVol->dayCounter(),
                                   referenceVol->volType(), referenceVol->shift()),
      referenceVol_(referenceVol), times_(times), moneyness_(moneyness), volSpreads_(volSpreads),
      stickyPriceTs_(stickyPriceTs), movingPriceTs_(movingPriceTs), stickyStrike_(stickyStrike), decayMode_(decayMode),
      yieldCurveRollDown_(yieldCurveRollDown), usePriceTermStructure_(true) {
    registerWith(stickyPriceTs_);
    registerWith(movingPriceTs_);
    init();
}

Date SpreadedBlackVolatilitySurfaceMoneyness::maxDate() const { return referenceVol_->maxDate(); }
Real SpreadedBlackVolatilitySurfaceMoneyness::minStrike() const { return referenceVol_->minStrike(); }
Real SpreadedBlackVolatilitySurfaceMoneyness::maxStrike() const { return referenceVol_->maxStrike(); }

void SpreadedBlackVolatilitySurfaceMoneyness::update() {
    LazyObject::update();
    BlackVolatilityTermStructure::update();
}

const std::vector<QuantLib::Real>& SpreadedBlackVolatilitySurfaceMoneyness::moneyness() const { return moneyness_; }

void SpreadedBlackVolatilitySurfaceMoneyness::performCalculations() const {
    originalRefDate_ = referenceVol_->referenceDate();
    actualRefDate_ = referenceDate();
    t0_ = referenceVol_->timeFromReference(actualRefDate_);
    for (Size j = 0; j < data_.columns(); ++j) {
        for (Size i = 0; i < data_.rows(); ++i) {
            data_(i, j) = volSpreads_[i][j]->value();
        }
    }
    volSpreadSurface_.update();
}

Real SpreadedBlackVolatilitySurfaceMoneyness::blackVolImpl(Time t, Real strike) const {

    calculate();
    QL_REQUIRE(!referenceVol_.empty(), "SpreadedBlackVolatilitySurfaceMoneyness: reference vol is empty");

    // the current moneyness
    Real m = moneynessFromStrike(t, strike, false);

    QL_REQUIRE(std::isfinite(m),
               "SpreadedBlackVolatilitySurfaceMoneyness: got invalid moneyness (dynamic reference) at t = "
                   << t << ", strike = " << strike << ": " << m);

    Real effStrike;
    if (stickyStrike_) {
        effStrike = strike;
    } else {
        effStrike = strikeFromMoneyness(t, m, true);
        QL_REQUIRE(std::isfinite(effStrike),
                   "SpreadedBlackVolatilitySurfaceMoneyness: got invalid strike from moneyness at t = "
                       << t << ", input strike = " << strike << ", moneyness = " << m);
    }

    Real m2 = moneynessFromStrike(t, strike, false);
    QL_REQUIRE(std::isfinite(m2),
               "SpreadedBlackVolatilitySurfaceMoneyness: got invalid moneyness (sticky reference) at t = "
                   << t << ", strike = " << strike << ": " << m2);
    std::cout << "t = " << t << ", strike = " << strike << ", m = " << m << ", effectiveStrike = " << effStrike
              << ", m2 = " << m2 << " vol(effectiveStrike) = " << referenceVol_->blackVol(t, effStrike) << std::endl;

    if (originalRefDate_ == actualRefDate_)
        return std::max(0.0, referenceVol_->blackVol(t, effStrike)) + volSpreadSurface_(t, m2);

    if (decayMode_ == ReactionToTimeDecay::ConstantVariance) {
        Real effStrike2 = strikeFromMoneyness(t, moneynessFromStrike(t, effStrike, true), true, true);
        return std::max(0.0, referenceVol_->blackVol(t, effStrike2)) + volSpreadSurface_(t, m2);
    } else {
        if (close_enough(t, 0.0)) {
            return 0;
        }
        Real effStrike2 = strikeFromMoneyness(t + t0_, moneynessFromStrike(t, effStrike, true), true, true);
        Real effStrike3 = strikeFromMoneyness(t0_, moneynessFromStrike(t0_, effStrike, true), true, true);
        return std::sqrt(std::max(0.0, referenceVol_->blackVariance(t + t0_, effStrike2) -
                                           referenceVol_->blackVariance(t0_, effStrike3)) /
                         t);
    }
}

Real SpreadedBlackVolatilitySurfaceMoneyness::getRollDownDiscount(const Handle<YieldTermStructure>& r, Time t,
                                                                  bool noRollDown) const {
    if (yieldCurveRollDown_ == YieldCurveRollDown::ConstantDiscounts || noRollDown) {
        return r->discount(t);
    } else {
        return r->discount(t + t0_) / r->discount(t0_);
    }
}

Real SpreadedBlackVolatilitySurfaceMoneyness::getRollDownForward(const Handle<PriceTermStructure>& p, Time t,
                                                                 bool noRollDown) const {
    if (yieldCurveRollDown_ == YieldCurveRollDown::ConstantDiscounts || noRollDown) {
        return p->price(t);
    } else {
        return p->price(t + t0_);
    }
}

Real SpreadedBlackVolatilitySurfaceMoneyness::forwardFromReference(Time t, bool stickyReference,
                                                                   bool noRollDown) const {
    if (stickyReference) {
        if (!stickySpot_.empty()) {
            QL_REQUIRE(!stickyDividendTs_.empty(),
                       "SpreadedBlackVolatilitySurfaceMoneyness: stickyDividendTs is empty");
            QL_REQUIRE(!stickyRiskFreeTs_.empty(),
                       "SpreadedBlackVolatilitySurfaceMoneyness: stickyRiskFreeTs is empty");
            return stickySpot_->value() * getRollDownDiscount(stickyDividendTs_, t, noRollDown) /
                   getRollDownDiscount(stickyRiskFreeTs_, t, noRollDown);
        }
        QL_REQUIRE(!stickyPriceTs_.empty(),
                   "SpreadedBlackVolatilitySurfaceMoneyness: stickySpot and stickyPriceTs are empty");
        QL_REQUIRE(volType() == VolatilityType::Normal,
                   "SpreadedBlackVolatilitySurfaceMoneyness: use of price curves is only permitted for normal vols");
        return getRollDownForward(stickyPriceTs_, t, noRollDown);
    }
    if (!movingSpot_.empty()) {
        QL_REQUIRE(!movingDividendTs_.empty(), "SpreadedBlackVolatilitySurfaceMoneyness: movingDividendTs is empty");
        QL_REQUIRE(!movingRiskFreeTs_.empty(), "SpreadedBlackVolatilitySurfaceMoneyness: movingRiskFreeTs is empty");
        return movingSpot_->value() * movingDividendTs_->discount(t) / movingRiskFreeTs_->discount(t);
    }
    QL_REQUIRE(!movingPriceTs_.empty(),
               "SpreadedBlackVolatilitySurfaceMoneyness: movingSpot and movingPriceTs are empty");
    QL_REQUIRE(volType() == VolatilityType::Normal,
               "SpreadedBlackVolatilitySurfaceMoneyness: use of price curves is only permitted for normal vols");
    return movingPriceTs_->price(t);
}

Real SpreadedBlackVolatilitySurfaceMoneyness::spotFromReference(bool stickyReference) const {
    const Handle<Quote>& spot = stickyReference ? stickySpot_ : movingSpot_;
    if (!spot.empty())
        return spot->value();
    const Handle<PriceTermStructure>& priceTs = stickyReference ? stickyPriceTs_ : movingPriceTs_;
    QL_REQUIRE(!priceTs.empty(), "SpreadedBlackVolatilitySurfaceMoneyness: neither spot quote nor price curve given for the "
                                    << (stickyReference ? "sticky" : "moving") << " reference");
    QL_REQUIRE(volType() == VolatilityType::Normal,
               "SpreadedBlackVolatilitySurfaceMoneyness: use of price curves is only permitted for normal vols");
    return priceTs->price(0.0);
}

Real SpreadedBlackVolatilitySurfaceMoneynessSpot::moneynessFromStrike(Time t, Real strike,
                                                                      const bool stickyReference) const {
    if (strike == Null<Real>() || close_enough(strike, 0.0)) {
        return 1.0;
    }
    return strike / spotFromReference(stickyReference);
}

Real SpreadedBlackVolatilitySurfaceMoneynessSpot::strikeFromMoneyness(Time t, Real moneyness,
                                                                      const bool stickyReference,
                                                                      const bool noRollDown) const {
    return moneyness * spotFromReference(stickyReference);
}

Real SpreadedBlackVolatilitySurfaceLogMoneynessSpot::moneynessFromStrike(Time t, Real strike,
                                                                         const bool stickyReference) const {
    if (strike == Null<Real>() || close_enough(strike, 0.0)) {
        return 0.0;
    }
    return std::log(strike / spotFromReference(stickyReference));
}

Real SpreadedBlackVolatilitySurfaceLogMoneynessSpot::strikeFromMoneyness(Time t, Real moneyness,
                                                                         const bool stickyReference,
                                                                         const bool noRollDown) const {
    return std::exp(moneyness) * spotFromReference(stickyReference);
}

Real SpreadedBlackVolatilitySurfaceMoneynessForward::moneynessFromStrike(Time t, Real strike,
                                                                         const bool stickyReference) const {
    if (strike == Null<Real>() || close_enough(strike, 0.0))
        return 1.0;
    else {
        return strike / forwardFromReference(t, stickyReference);
    }
}

Real SpreadedBlackVolatilitySurfaceMoneynessForward::strikeFromMoneyness(Time t, Real moneyness,
                                                                         const bool stickyReference,
                                                                         const bool noRollDown) const {
    return moneyness * forwardFromReference(t, stickyReference, noRollDown);
}

Real SpreadedBlackVolatilitySurfaceLogMoneynessForward::moneynessFromStrike(Time t, Real strike,
                                                                            const bool stickyReference) const {
    if (strike == Null<Real>() || close_enough(strike, 0.0))
        return 0.0;
    else {
        return std::log(strike / forwardFromReference(t, stickyReference));
    }
}

Real SpreadedBlackVolatilitySurfaceLogMoneynessForward::strikeFromMoneyness(Time t, Real moneyness,
                                                                            const bool stickyReference,
                                                                            const bool noRollDown) const {
    return std::exp(moneyness) * forwardFromReference(t, stickyReference, noRollDown);
}

Real SpreadedBlackVolatilitySurfaceStdDevs::moneynessFromStrike(Time t, Real strike, const bool stickyReference) const {
    if (strike == Null<Real>() || close_enough(strike, 0.0) || close_enough(t, 0.0))
        return 0.0;
    else {
        Real stickyForward = forwardFromReference(t, true);
        Real forward = stickyReference ? stickyForward : forwardFromReference(t, false);
        // We use the sticky forward to read the vol for the definition of the standardised moneyness to
        // avoid that this changes under forward curve changes. In the end this is a matter of definition and
        // we might want to revise this later.
        Real vol = referenceVol_->blackVol(t, stickyForward);
        return std::log(strike / forward) / (vol * std::sqrt(t));
    }
}

Real SpreadedBlackVolatilitySurfaceStdDevs::strikeFromMoneyness(Time t, Real moneyness, const bool stickyReference,
                                                                const bool noRollDown) const {
    Real stickyForward = forwardFromReference(t, true, true);
    Real forward = stickyReference ? stickyForward : forwardFromReference(t, false, true);
    // We use the sticky forward to read the vol for the definition of the standardised moneyness to
    // avoid that this changes under forward curve changes. In the end this is a matter of definition and
    // we might want to revise this later.
    Real vol = referenceVol_->blackVol(t, stickyForward);
    return std::exp(moneyness * vol * std::sqrt(t)) * forward;
}

Real SpreadedBlackVolatilitySurfaceMoneynessSpotAbsolute::moneynessFromStrike(Time t, Real strike,
                                                                              const bool stickyReference) const {
    if (strike == Null<Real>() || (close_enough(strike, 0.0) && volType() == VolatilityType::ShiftedLognormal)) {
        return 0.0;
    }
    return strike - spotFromReference(stickyReference);
}

Real SpreadedBlackVolatilitySurfaceMoneynessSpotAbsolute::strikeFromMoneyness(Time t, Real moneyness,
                                                                              const bool stickyReference,
                                                                              const bool noRollDown) const {
    return moneyness + spotFromReference(stickyReference);
}

Real SpreadedBlackVolatilitySurfaceMoneynessForwardAbsolute::moneynessFromStrike(Time t, Real strike,
                                                                                 const bool stickyReference) const {
    if (strike == Null<Real>() || (close_enough(strike, 0.0) && volType() == VolatilityType::ShiftedLognormal)) {
        return 0.0;
    } else {
        return strike - forwardFromReference(t, stickyReference);
    }
}

Real SpreadedBlackVolatilitySurfaceMoneynessForwardAbsolute::strikeFromMoneyness(Time t, Real moneyness,
                                                                                 const bool stickyReference,
                                                                                 const bool noRollDown) const {
    return moneyness + forwardFromReference(t, stickyReference, noRollDown);
}

} // namespace QuantExt
