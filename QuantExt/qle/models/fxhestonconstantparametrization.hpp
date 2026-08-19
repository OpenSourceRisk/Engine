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

/*! \file fxhestonconstantparametrization.hpp
    \brief FX Heston parametrization, constant parameters in time
    \ingroup models
*/

#pragma once

#include <ql/handle.hpp>
#include <qle/models/fxhestonparametrization.hpp>

namespace QuantExt {
using namespace QuantLib;

class FxHestonConstantParametrization : public FxHestonParametrization {
public:
    FxHestonConstantParametrization(const Currency& foreignCurrency, const Handle<Quote>& fxSpotToday, const Real v0,
                                    const Real theta, const Real kappa, const Real sigma, const Real rho);

    Real theta(const Time t) const override;
    Real kappa(const Time t) const override;
    Real sigma(const Time t) const override;
    Real rho(const Time t) const override;

    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;

private:
    Handle<Quote> fxSpotToday_;
    ext::shared_ptr<PseudoParameter> theta_, kappa_, sigma_, rho_;
};

} // namespace QuantExt
