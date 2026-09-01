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

namespace {
template <class... Ts> struct overloaded : Ts... {
    using Ts::operator()...;
};
} // namespace

GenericHestonModel::GenericHestonModel(const ext::shared_ptr<HestonModel>& model) : model_(model) {
    /* We do _not_ directly register with model here, because we need to call generateArguments() on the underlying
       model from our generateArguments() here. However, since generateArguments() is protected, so we have to use
       update() instead and with the registration this would cause circular calls.
       We instead register with the observables of the model. */
    registerWithObservables(model);
    arguments_.resize(5);
    for (Size i = 0; i < 5; ++i) {
        arguments_[i] = ext::shared_ptr<Parameter>(const_cast<Parameter*>(&model->arguments()[i]), null_deleter());
    }
}

GenericHestonModel::GenericHestonModel(const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& model)
    : model_(model) {
    registerWithObservables(model);
    arguments_.resize(5);
    for (Size i = 0; i < 5; ++i)
        arguments_[i] = ext::shared_ptr<Parameter>(const_cast<Parameter*>(&model->arguments()[i]), null_deleter());
}

Real GenericHestonModel::theta(Time t) const {
    return std::visit(
        overloaded{[](const ext::shared_ptr<HestonModel>& m) -> Real { return m->theta(); },
                   [&t](const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& m) -> Real { return m->theta(t); }},
        model_);
}

Real GenericHestonModel::kappa(Time t) const {
    return std::visit(
        overloaded{[](const ext::shared_ptr<HestonModel>& m) -> Real { return m->kappa(); },
                   [&t](const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& m) -> Real { return m->kappa(t); }},
        model_);
}

Real GenericHestonModel::sigma(Time t) const {
    return std::visit(
        overloaded{[](const ext::shared_ptr<HestonModel>& m) -> Real { return m->sigma(); },
                   [&t](const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& m) -> Real { return m->sigma(t); }},
        model_);
}

Real GenericHestonModel::rho(Time t) const {
    return std::visit(
        overloaded{[](const ext::shared_ptr<HestonModel>& m) -> Real { return m->rho(); },
                   [&t](const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& m) -> Real { return m->rho(t); }},
        model_);
}

Real GenericHestonModel::v0() const {
    return std::visit(
        overloaded{[](const ext::shared_ptr<HestonModel>& m) -> Real { return m->v0(); },
                   [](const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& m) -> Real { return m->v0(); }},
        model_);
}

Real GenericHestonModel::s0() const {
    return std::visit(
        overloaded{[](const ext::shared_ptr<HestonModel>& m) -> Real { return m->process()->initialValues()[0]; },
                   [](const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& m) -> Real { return m->s0(); }},
        model_);
}

GenericHestonModel::operator ext::shared_ptr<HestonModel>() {
    return std::visit(
        overloaded{
            [](const ext::shared_ptr<HestonModel>& m) { return m; },
            [](const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& m) -> ext::shared_ptr<HestonModel> {
                QL_FAIL("GenericHetonModel::operator shared_ptr<HestonModel>(): got PiecewiseTimeDependentHestonModel");
            }},
        model_);
}

GenericHestonModel::operator ext::shared_ptr<PiecewiseTimeDependentHestonModel>() {
    return std::visit(
        overloaded{
            [](const ext::shared_ptr<HestonModel>& m) -> ext::shared_ptr<PiecewiseTimeDependentHestonModel> {
                QL_FAIL("GenericHetonModel::operator shared_ptr<PiecewiseTimeDependentHestonModel>(): got HestonModel");
            },
            [](const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& m) { return m; }},
        model_);
}

void GenericHestonModel::generateArguments() {
    return std::visit(
        overloaded{[](const ext::shared_ptr<HestonModel>& m) { m->update(); },
                   [](const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& m) { m->update(); }},
        model_);
}

void FxHestonParametrization::updateParametrization() const { heston_->update(); }

FxHestonParametrization::FxHestonParametrization(const Currency& foreignCurrency, const Handle<Quote>& fxSpotToday,
                                                 const Handle<GenericHestonModel>& heston)
    : Parametrization(foreignCurrency), fxSpotToday_(fxSpotToday), heston_(heston) {}

void FxHestonParametrization::performCalculations() const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::performCalculations(): got empty model handle");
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
    return heston_->rho(t);
}

Real FxHestonParametrization::sigma(const Time t) const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::sigma(): empty model handle");
    return heston_->rho(t);
}

Real FxHestonParametrization::rho(const Time t) const {
    QL_REQUIRE(!heston_.empty(), "FxHestonParametrization::rho(): empty model handle");
    return heston_->rho(t);
}

Size FxHestonParametrization::numberOfParameters() const {
    return 5;
}

const QuantLib::ext::shared_ptr<Parameter> FxHestonParametrization::parameter(const Size i) const {
    calculate();
    QL_REQUIRE(i < arguments_.size(), "FxHestonParametrization::parameter(" << i << "): out of bounds, expected 0..."
                                                                            << arguments_.size() - 1);
    if (arguments_.empty())
        return Parametrization::parameter(i);
    else
        return arguments_[i];
}

} // namespace QuantExt
