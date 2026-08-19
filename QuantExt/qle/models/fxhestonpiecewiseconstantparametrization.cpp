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

#include <qle/models/fxhestonpiecewiseconstantparametrization.hpp>

using namespace QuantLib;

namespace QuantExt {

FxHestonPiecewiseConstantParametrization::FxHestonPiecewiseConstantParametrization(
    const Currency& foreignCurrency, const Handle<Quote>& fxSpotToday, const Real v0, const Array& times,
    const Array& theta, const Array& kappa, const Array& sigma, const Array& rho)
    : FxHestonParametrization(foreignCurrency, fxSpotToday, v0), times_(times),
      theta_(ext::make_shared<PseudoParameter>(times.size() + 1)),
      kappa_((ext::make_shared<PseudoParameter>(times.size() + 1))),
      sigma_((ext::make_shared<PseudoParameter>(times.size() + 1))),
      rho_((ext::make_shared<PseudoParameter>(times.size() + 1))) {

    QL_REQUIRE(theta.size() == times_.size() + 1, "FxHestonPiecewiseConstantParametrization: theta("
                                                      << theta.size() << ") not consistent with times ("
                                                      << times_.size() << ")");
    QL_REQUIRE(kappa.size() == times_.size() + 1, "FxHestonPiecewiseConstantParametrization: kappa("
                                                      << kappa.size() << ") not consistent with times ("
                                                      << times_.size() << ")");
    QL_REQUIRE(sigma.size() == times_.size() + 1, "FxHestonPiecewiseConstantParametrization: sigma("
                                                      << sigma.size() << ") not consistent with times ("
                                                      << times_.size() << ")");
    QL_REQUIRE(rho.size() == times_.size() + 1, "FxHestonPiecewiseConstantParametrization: rho("
                                                    << rho.size() << ") not consistent with times (" << times_.size()
                                                    << ")");

    for (Size k = 0; k < times_.size() + 1; ++k) {
        theta_->setParam(k, theta[k]);
        kappa_->setParam(k, kappa[k]);
        sigma_->setParam(k, sigma[k]);
        rho_->setParam(k, rho[k]);
    }
}

Size FxHestonPiecewiseConstantParametrization::timeIndex(const QuantLib::Time t) const {
    return std::distance(times_.begin(), std::upper_bound(times_.begin(), times_.end(), t));
}

Real FxHestonPiecewiseConstantParametrization::theta(const Time t) const {
    return theta_->params()[timeIndex(t)];
}
Real FxHestonPiecewiseConstantParametrization::kappa(const Time t) const {
    return kappa_->params()[timeIndex(t)];
}
Real FxHestonPiecewiseConstantParametrization::sigma(const Time t) const {
    return sigma_->params()[timeIndex(t)];
}
Real FxHestonPiecewiseConstantParametrization::rho(const Time t) const { return rho_->params()[timeIndex(t)]; }

const QuantLib::ext::shared_ptr<Parameter> FxHestonPiecewiseConstantParametrization::parameter(const Size i) const {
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
        QL_FAIL("FxHestonPiecewiseConstantParametrization::parameter(" << i << ") out of range 0...4");
    }
}

} // namespace QuantExt
