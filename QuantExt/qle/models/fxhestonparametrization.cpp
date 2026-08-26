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

namespace QuantExt {

namespace {
template <class... Ts> struct overloaded : Ts... {
    using Ts::operator()...;
};
} // namespace

FxHestonParametrization::FxHestonParametrization(const Currency& foreignCurrency, const Handle<Quote>& fxSpotToday,
                                                 const NonObservableHandle<GenericHestonModel>& heston)
    : Parametrization(foreignCurrency), fxSpotToday_(fxSpotToday), heston_(heston) {}

Handle<Quote> FxHestonParametrization::fxSpotToday() const { return fxSpotToday_; }

Real FxHestonParametrization::v0() const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::v0(): empty model handle");
    return std::visit(overloaded{[](const HestonModel& m) -> Real { return m.v0(); },
                                 [](const PiecewiseTimeDependentHestonModel& m) -> Real { return m.v0(); }},
                      **heston_);
}

Real FxHestonParametrization::theta(const Time t) const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::v0(): empty model handle");
    return std::visit(overloaded{[](const HestonModel& m) -> Real { return m.theta(); },
                                 [t](const PiecewiseTimeDependentHestonModel& m) -> Real { return m.theta(t); }},
                      **heston_);
}

Real FxHestonParametrization::kappa(const Time t) const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::v0(): empty model handle");
    return std::visit(overloaded{[](const HestonModel& m) -> Real { return m.kappa(); },
                                 [t](const PiecewiseTimeDependentHestonModel& m) -> Real { return m.kappa(t); }},
                      **heston_);
}

Real FxHestonParametrization::sigma(const Time t) const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::v0(): empty model handle");
    return std::visit(overloaded{[](const HestonModel& m) -> Real { return m.sigma(); },
                                 [t](const PiecewiseTimeDependentHestonModel& m) -> Real { return m.sigma(t); }},
                      **heston_);
}

Real FxHestonParametrization::rho(const Time t) const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::v0(): empty model handle");
    return std::visit(overloaded{[](const HestonModel& m) -> Real { return m.rho(); },
                                 [t](const PiecewiseTimeDependentHestonModel& m) -> Real { return m.rho(t); }},
                      **heston_);
}

} // namespace QuantExt
