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

/*! \file fxhestonparametrization.hpp
    \brief FX Heston parametrization
    \ingroup models
*/

#pragma once

#include <qle/models/parametrization.hpp>
#include <qle/models/linkablecalibratedmodel.hpp>

#include <ql/handle.hpp>
#include <ql/quote.hpp>

namespace QuantLib {
class HestonModel;
class PiecewiseTimeDependentHestonModel;
}; // namespace QuantLib

namespace QuantExt {
using namespace QuantLib;

/* Single interface for HestonModel, PiecewiseTimeDependentHestonModel, derived from LinkableCalibratedModel.
   The parameters within the LinkableCalibratedModel are references to the source model's arguments. */
class GenericHestonModel : public LinkableCalibratedModel {
public:
    explicit GenericHestonModel(const ext::shared_ptr<HestonModel>& model);
    explicit GenericHestonModel(const ext::shared_ptr<PiecewiseTimeDependentHestonModel>& model);

    Real theta(Time t) const;
    Real kappa(Time t) const;
    Real sigma(Time t) const;
    Real rho(Time t) const;
    Real v0() const;
    Real s0() const;

    explicit operator ext::shared_ptr<HestonModel>();
    explicit operator ext::shared_ptr<PiecewiseTimeDependentHestonModel>();

private:
    void generateArguments();
    using Model = std::variant<ext::shared_ptr<HestonModel>, ext::shared_ptr<PiecewiseTimeDependentHestonModel>>;
    Model model_;
};

/* Parametrization based on GenericHestonModel */
class FxHestonParametrization : public Parametrization, QuantLib::LazyObject {
public:
    FxHestonParametrization(const Currency& foreignCurrency, const Handle<Quote>& fxSpotToday,
                            const Handle<GenericHestonModel>& heston);

    void performCalculations() const override;

    Handle<Quote> fxSpotToday() const;
    Real v0() const;
    virtual Real theta(const Time t) const;
    virtual Real kappa(const Time t) const;
    virtual Real sigma(const Time t) const;
    virtual Real rho(const Time t) const;

    void updateParametrization() const override;
    Size numberOfParameters() const override;
    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;

protected:
    Handle<Quote> fxSpotToday_;
    Handle<GenericHestonModel> heston_;
    mutable std::vector<ext::shared_ptr<Parameter>> arguments_;
};

} // namespace QuantExt
