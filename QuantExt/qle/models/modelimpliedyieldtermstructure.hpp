/*
 Copyright (C) 2022 Quaternion Risk Management Ltd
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

/*! \file modelimpliedyieldtermstructure.hpp
    \brief yield term structure implied by an IR model
    \ingroup models
*/

#pragma once

#include <qle/models/irmodel.hpp>

#include <ql/termstructures/yieldtermstructure.hpp>
#include <ql/math/comparison.hpp>

#include <ql/processes/pathindependentcache.hpp>

namespace QuantExt {
using namespace QuantLib;

//! IR Implied Yield Term Structure
/*! The termstructure has the reference date of the model's
    termstructure at construction, but you can vary this
    as well as the state.
    The purely time based variant is mainly there for
    perfomance reasons, note that it does not provide the
    full term structure interface and does not send
    notifications on reference time updates.

        \ingroup models
 */

class ModelImpliedYieldTermStructure : public YieldTermStructure {
public:
    ModelImpliedYieldTermStructure(const QuantLib::Handle<IrModel>& model, const DayCounter& dc = DayCounter(),
                                   const bool purelyTimeBased = false);

    Date maxDate() const override;
    Time maxTime() const override;

    const Date& referenceDate() const override;

    virtual void referenceDate(const Date& d);
    virtual void referenceTime(const Time t);
    void state(const Array& s);
    void move(const Date& d, const Array& s);
    void move(const Time t, const Array& s);

    virtual void update() override;

    /*! Cache state-independent discount bond parameters for a repeating simulation grid.

        The cache is organized by discount-query position: the first query after move() uses one
        PathIndependentCache<Array>, the second query uses another, etc. Each of these caches stores
        parameters for simulationDates distinct reference times. Thus query position selects the
        pillar, and the reference time selects the simulation date within that pillar's cache.
        The first traversal populates the caches; subsequent paths reuse the parameters with new states.

        This is intended for a fixed date/pillar schedule, as in CrossAssetModelScenarioGenerator:
        - Traverse the same distinct reference times in the same order on every path.
        - At each date, issue the same number and order of discount queries on every path.
          A query's maturity may differ between dates, but must repeat at that date on subsequent paths.
        - Each query position must be visited on simulationDates distinct reference times before
          repeating the grid. Count only dates that actually reach discountBond(); e.g. the forward-
          corrected curve bypasses it at reference time zero.
        - move(), referenceDate(), referenceTime() and state() reset the query position. Do not reset
          it partway through a date's query sequence unless replaying that sequence from the start.

        Variable query counts can leave individual caches unready, preventing reuse. Changed dates,
        maturities or query order can cause validation errors; arbitrary query schedules are unsupported.
        Pass zero to disable caching. Model and curve updates invalidate all cached parameters, so
        reuse after an update requires another complete grid traversal. Models without precomputation
        support continue to use their ordinary discountBond() implementation. */
    void enableCache(Size simulationDates) {
        simulationDates_ = simulationDates;
        discountBondParameters_.clear();
        discountQuery_ = 0;
    }

protected:
    Real discountImpl(Time t) const override;
    Real discountBond(Time t, const Handle<YieldTermStructure>& discountCurve = Handle<YieldTermStructure>()) const;

    const QuantLib::Handle<IrModel> model_;
    const bool purelyTimeBased_;
    Date referenceDate_;
    Real relativeTime_;
    Array state_;

private:
    Size simulationDates_ = 0;
    mutable Size discountQuery_ = 0;
    mutable std::vector<PathIndependentCache<Array>> discountBondParameters_;
};

//! Model Implied Yts Fwd Corrected
/*! the target curve should have a reference date consistent with
  the model's term structure

  \ingroup models
*/
class ModelImpliedYtsFwdFwdCorrected : public ModelImpliedYieldTermStructure {
public:
    ModelImpliedYtsFwdFwdCorrected(const QuantLib::Handle<IrModel>& model,
                                   const Handle<YieldTermStructure> targetCurve, const DayCounter& dc = DayCounter(),
                                   const bool purelyTimeBased = false);

    void referenceDate(const Date& d) override;
    void referenceTime(const Time t) override;

protected:
    Real discountImpl(Time t) const override;

private:
    const Handle<YieldTermStructure> targetCurve_;
};

//! Model Implied Yts Spot Corrected
/*! the target curve should have a reference date consistent with
  the model's term structure

  \ingroup models
*/
class ModelImpliedYtsSpotCorrected : public ModelImpliedYieldTermStructure {
public:
    ModelImpliedYtsSpotCorrected(const QuantLib::Handle<IrModel>& model, const Handle<YieldTermStructure> targetCurve,
                                 const DayCounter& dc, const bool purelyTimeBased);

protected:
    Real discountImpl(Time t) const override;

private:
    const Handle<YieldTermStructure> targetCurve_;
};

// inline

inline Date ModelImpliedYieldTermStructure::maxDate() const {
    // we don't care - let the underlying classes throw
    // exceptions if applicable
    return Date::maxDate();
}

inline Time ModelImpliedYieldTermStructure::maxTime() const {
    // see maxDate
    return QL_MAX_REAL;
}

inline const Date& ModelImpliedYieldTermStructure::referenceDate() const {
    QL_REQUIRE(!purelyTimeBased_, "reference date not available for purely "
                                  "time based term structure");
    return referenceDate_;
}

inline void ModelImpliedYieldTermStructure::referenceDate(const Date& d) {
    QL_REQUIRE(!purelyTimeBased_, "reference date not available for purely "
                                  "time based term structure");
    referenceDate_ = d;
    relativeTime_ = dayCounter().yearFraction(model_->termStructure()->referenceDate(), referenceDate_);
    discountQuery_ = 0;
    notifyObservers();
}

inline void ModelImpliedYtsFwdFwdCorrected::referenceDate(const Date& d) {
    ModelImpliedYieldTermStructure::referenceDate(d);
}

inline void ModelImpliedYieldTermStructure::referenceTime(const Time t) {
    QL_REQUIRE(purelyTimeBased_, "reference time can only be set for purely "
                                 "time based term structure");
    relativeTime_ = t;
    discountQuery_ = 0;
    notifyObservers();
}

inline void ModelImpliedYtsFwdFwdCorrected::referenceTime(const Time t) {
    ModelImpliedYieldTermStructure::referenceTime(t);
}

inline void ModelImpliedYieldTermStructure::state(const Array& s) {
    state_ = s;
    discountQuery_ = 0;
    notifyObservers();
}

inline void ModelImpliedYieldTermStructure::move(const Date& d, const Array& s) {
    state_ = s;
    referenceDate(d);
}

inline void ModelImpliedYieldTermStructure::move(const Time t, const Array& s) {
    state_ = s;
    referenceTime(t);
    notifyObservers();
}

inline void ModelImpliedYieldTermStructure::update() {
    discountBondParameters_.clear();
    discountQuery_ = 0;
    if (!purelyTimeBased_) {
        relativeTime_ = dayCounter().yearFraction(model_->termStructure()->referenceDate(), referenceDate_);
    }
    notifyObservers();
}

inline Real ModelImpliedYieldTermStructure::discountImpl(Time t) const {
    QL_REQUIRE(t >= 0.0, "negative time (" << t << ") given");
    return discountBond(t);
}

inline Real ModelImpliedYieldTermStructure::discountBond(
    Time t, const Handle<YieldTermStructure>& discountCurve) const {
    if (simulationDates_ == 0 || !model_->supportsDiscountBondPrecomputation())
        return model_->discountBond(relativeTime_, relativeTime_ + t, state_, discountCurve);
    if (discountQuery_ == discountBondParameters_.size())
        discountBondParameters_.emplace_back(simulationDates_);
    auto& cache = discountBondParameters_[discountQuery_++];
    if (!cache.ready()) {
        const auto parameters = model_->precomputeDiscountBondParameters(relativeTime_, relativeTime_ + t, discountCurve);
        cache.add(parameters, relativeTime_, t);
        return model_->discountBond(parameters, state_);
    }
    return model_->discountBond(cache.get(relativeTime_, t), state_);
}

inline Real ModelImpliedYtsFwdFwdCorrected::discountImpl(Time t) const {
    QL_REQUIRE(t >= 0.0, "negative time (" << t << ") given");
    // if relativeTime_ is close to zero, we return the discount factor directly from the target curve
    if (QuantLib::close_enough(relativeTime_, 0.0)) {
        return targetCurve_->discount(t);
    } else {
        return discountBond(t, targetCurve_);
    }
}

inline Real ModelImpliedYtsSpotCorrected::discountImpl(Time t) const {
    QL_REQUIRE(t >= 0.0, "negative time (" << t << ") given");
    return ModelImpliedYieldTermStructure::discountImpl(t) * targetCurve_->discount(t) *
           model_->termStructure()->discount(relativeTime_) / model_->termStructure()->discount(relativeTime_ + t);
}

} // namespace QuantExt
