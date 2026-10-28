/*
 Copyright (C) 2025 Quaternion Risk Management Ltd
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

#include <qle/processes/commodityschwartznfstateprocess.hpp>

#include <ql/processes/eulerdiscretization.hpp>

namespace QuantExt {

Array CommoditySchwartzNfStateProcess::initialValues() const { return Array(size(), 0.0); }

Array CommoditySchwartzNfStateProcess::drift(Time t, const Array& s) const {
    if (parametrization_->driftFreeState())
        return Array(parametrization_->n(), 0.0);

    Array kappa;
    if (!kappaCache_.ready()) {
        kappa = parametrization_->kappa(t);
        kappaCache_.add(kappa, t);
    } else {
        kappa = kappaCache_.get(t);
    }

    Array x(s.begin(), std::next(s.begin(), parametrization_->n()));
    return -kappa * x;
}

Matrix CommoditySchwartzNfStateProcess::diffusion(Time t, const Array& s) const {
    bool driftFreeState = parametrization_->driftFreeState();

    if (!diffusionCache_.ready()) {

        Matrix res(size(), factors(), 0.0);
        for (Size i = 0; i < parametrization_->n(); ++i) {
            for (Size j = 0; j < res.columns(); ++j) {
                res(i, j) = driftFreeState ? 
                    // see (2.5) for the diffusion part
                    //transpose(g(t))
                    parametrization_->g(t)(j, i) :
                    // see (2.21) for the diffusion part
                    // transpose(sigma_x(t))
                    parametrization_->sigma_x(t)(j, i);
            }
        }
        // note: the rest of the diffusion rows (if present for the aux state) is zero

        diffusionCache_.add(res, t);
        return res;

    } else {
        return diffusionCache_.get(t);
    }
}

void CommoditySchwartzNfStateProcess::resetCache(const Size timeSteps) const {
    kappaCache_ = PathIndependentCache<Array>(timeSteps);
    diffusionCache_ = PathIndependentCache<Matrix>(timeSteps);
    parametrization_->updateParametrization();
}


} // namespace QuantExt
