/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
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

#include <qle/processes/irhwstateprocess.hpp>

namespace QuantExt {

Array IrHwStateProcess::initialValues() const { return Array(size(), 0.0); }

Array IrHwStateProcess::drift(Time t, const Array& s) const {

    Matrix y;
    if (!yCache_.ready()) {
        y = parametrization_->y(t);
        yCache_.add(y, t);
    } else {
        y = yCache_.get(t);
    }

    Array kappa(parametrization_->n());
    if (!kappaCache_.ready()) {
        kappa = parametrization_->kappa(t);
        kappaCache_.add(kappa, t);
    } else {
        kappa = kappaCache_.get(t);
    }

    bool ba = evaluateBankAccount_ && measure_ == IrModel::Measure::BA;
    Array result(parametrization_->n() + (ba ? 1 : 0), 0.0);

    Array ones(parametrization_->n(), 1.0);
    Array x(s.begin(), std::next(s.begin(), parametrization_->n()));
    Array drift_x = y * ones - kappa * x;

    std::copy(drift_x.begin(), drift_x.end(), result.begin());

    if (ba) {
        result[parametrization_->n()] = std::accumulate(x.begin(), x.end(), 0.0);
    }

    return result;
}

Matrix IrHwStateProcess::diffusion(Time t, const Array& s) const {

    Matrix res(size(), factors());

    if (!diffusionCache_.ready()) {
        for (Size i = 0; i < parametrization_->n(); ++i) {
            for (Size j = 0; j < res.columns(); ++j) {
                res(i, j) = parametrization_->sigma_x(t)(j, i);
            }
        }
        // note: the rest of the diffusion rows (if present for the aux state) is zero
        for (Size i = parametrization_->n(); i < size(); ++i) {
            for (Size j = 0; j < res.columns(); ++j) {
                res(i, j) = 0.0;
            }
        }
        diffusionCache_.add(res, t);
    } else {
        res = diffusionCache_.get(t);
    }

    return res;
}

void IrHwStateProcess::resetCache(const Size timeSteps) const {
    kappaCache_ = PathIndependentCache<Array>(timeSteps);
    yCache_ = PathIndependentCache<Matrix>(timeSteps);
    diffusionCache_ = PathIndependentCache<Matrix>(timeSteps);
    parametrization_->updateParametrization();
}

} // namespace QuantExt
