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

#include <qle/models/fxhestonconstantparametrization.hpp>

using namespace QuantLib;

namespace QuantExt {

FxHestonConstantParametrization::FxHestonConstantParametrization(const Currency& foreignCurrency,
                                                                 const Handle<Quote>& fxSpotToday, const Real v0,
                                                                 const Real theta, const Real kappa, const Real sigma,
                                                                 const Real rho)
    : FxHestonParametrization(foreignCurrency, fxSpotToday, v0), theta_(ext::make_shared<PseudoParameter>(1)),
      kappa_(ext::make_shared<PseudoParameter>(1)), sigma_(ext::make_shared<PseudoParameter>(1)),
      rho_(ext::make_shared<PseudoParameter>(1)) {
    theta_->setParam(0, theta);
    kappa_->setParam(0, theta);
    sigma_->setParam(0, theta);
    rho_->setParam(0, theta);
}

Real FxHestonConstantParametrization::theta(const Time t) const { return theta_->params()[0]; }
Real FxHestonConstantParametrization::kappa(const Time t) const { return kappa_->params()[0]; }
Real FxHestonConstantParametrization::sigma(const Time t) const { return sigma_->params()[0]; }
Real FxHestonConstantParametrization::rho(const Time t) const { return rho_->params()[0]; }

const QuantLib::ext::shared_ptr<Parameter> FxHestonConstantParametrization::parameter(const Size i) const {
    switch (i) {
    case 0:
        return v0_;
    case 1:
        return theta_;
    case 2:
        return kappa_;
    case 3:
        return sigma_;
    case 4:
        return rho_;
    default:
        QL_FAIL("FxHestonConstantParametrization::parameter(" << i << ") out of range 0...4");
    }
}

} // namespace QuantExt
