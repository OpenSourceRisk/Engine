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
#include <qle/utilities/nonobservablehandle.hpp>

#include <ql/handle.hpp>
#include <ql/termstructures/yieldtermstructure.hpp>
#include <ql/utilities/observablevalue.hpp>

namespace QuantLib {
    class HestonModel;
    class PiecewiseTimeDependentHestonModel;
};

namespace QuantExt {
using namespace QuantLib;

using GenericHestonModel = std::variant<QuantLib::HestonModel, QuantLib::PiecewiseTimeDependentHestonModel>;

class FxHestonParametrization : public Parametrization {
public:
    FxHestonParametrization(const Currency& foreignCurrency, const Handle<Quote>& fxSpotToday,
                            const NonObservableHandle<GenericHestonModel>& heston);

    Handle<Quote> fxSpotToday() const;
    Real v0() const;
    virtual Real theta(const Time t) const;
    virtual Real kappa(const Time t) const;
    virtual Real sigma(const Time t) const;
    virtual Real rho(const Time t) const;

    Size numberOfParameters() const override { return 5; }

protected:
    Handle<Quote> fxSpotToday_;
    QuantExt::NonObservableHandle<GenericHestonModel> heston_;
};

} // namespace QuantExt
