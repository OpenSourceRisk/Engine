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
    \brief FX Heston parametrization, piecwise constant parameters in time
    \ingroup models
*/

#pragma once

#include <ql/handle.hpp>
#include <qle/models/fxhestonparametrization.hpp>

namespace QuantExt {
using namespace QuantLib;

class FxHestonPiecewiseConstantParametrization
    : public FxHestonParametrization {
public:
    FxHestonPiecewiseConstantParametrization(const Currency& foreignCurrency, const Handle<Quote>& fxSpotToday,
                                             const Real v0, const Array& times, const Array& theta, const Array& kapa,
                                             const Array& sigma, const Array& rho);

    Real theta(const Time t) const override;
    Real kappa(const Time t) const override;
    Real sigma(const Time t) const override;
    Real rho(const Time t) const override;

    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;

private:
    Size timeIndex(const Time t) const;

    Handle<Quote> fxSpotToday_;
    Array times_;
    ext::shared_ptr<PseudoParameter> theta_, kappa_, sigma_, rho_;
};

} // namespace QuantExt
