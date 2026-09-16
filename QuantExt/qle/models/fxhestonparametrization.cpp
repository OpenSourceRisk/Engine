/*
 Copyright (C) 2026 Quaternion Risk Management Ltd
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

#include <qle/models/fxhestonparametrization.hpp>

#include <ql/models/equity/hestonmodel.hpp>
#include <ql/models/equity/piecewisetimedependenthestonmodel.hpp>

#include <ql/utilities/null_deleter.hpp>

namespace QuantExt {

void FxHestonParametrization::updateParametrization() const {
    if (!heston_.empty())
        heston_->update();
}

FxHestonParametrization::FxHestonParametrization(const Currency& foreignCurrency, const Handle<Quote>& fxSpotToday,
                                                 const Handle<GenericHestonModel>& heston)
    : Parametrization(foreignCurrency), fxSpotToday_(fxSpotToday), heston_(heston) {}

void FxHestonParametrization::performCalculations() const {
    if (heston_.empty())
        arguments_.clear();
    else
        arguments_ = heston_->arguments();
}

Handle<Quote> FxHestonParametrization::fxSpotToday() const { return fxSpotToday_; }

Real FxHestonParametrization::v0() const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::v0(): empty model handle");
    return heston_->v0();
}

Real FxHestonParametrization::theta(const Time t) const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::theta(): empty model handle");
    return heston_->theta(t);
}

Real FxHestonParametrization::kappa(const Time t) const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::kappa(): empty model handle");
    return heston_->kappa(t);
}

Real FxHestonParametrization::sigma(const Time t) const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::sigma(): empty model handle");
    return heston_->sigma(t);
}

Real FxHestonParametrization::rho(const Time t) const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::rho(): empty model handle");
    return heston_->rho(t);
}

Size FxHestonParametrization::numberOfParameters() const { return 5; }

const QuantLib::ext::shared_ptr<Parameter> FxHestonParametrization::parameter(const Size i) const {
    calculate();
    QL_REQUIRE(i < 5, "FxHestonParametrization::parameter(" << i << "): out of bounds, expected 0...4");
    if (arguments_.empty())
        return Parametrization::parameter(i);
    else
        return arguments_[i];
}

} // namespace QuantExt
