/*
 Copyright (C) 2026 AcadiaSoft, Inc.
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

#include <qle/processes/irqgstateprocess.hpp>

namespace QuantExt {

Array IrHwStateProcess::initialValues() const { return Array(size(), 0.0); }

Array IrHwStateProcess::drift(Time t, const Array& s) const {

    // todo cache

    bool ba = evaluateBankAccount_ && measure_ == IrModel::Measure::BA;

    Array result(parametrization_->n() + 1 + (ba ? parametrization_->n() : 0), 0.0);

    Array x(s.begin(), std::next(s.begin(), parametrization_->n()));
    Array drift_x = -parametrization_->kappa(t) * x;

    std::copy(drift_x.begin(), drift_x.end(), result.begin());

    if (ba) {
        // ??? check...
        std::copy drift(x.begin(), x.end(), std::next(result.begin(), parametrization_->n() + 1));
    }

    return result;
}

Matrix IrHwStateProcess::diffusion(Time t, const Array& s) const {

    // todo cache

    Matrix result(size(), factors(), 0.0);

    for (Size i = 0; i < parametrization_->n(); ++i) {
        for (Size j = 0; j < result.columns(); ++j) {
            result(i, j) = parametrization_->sigma_x(t)(j, i);
        }
    }

    result(parametrization_->n(), parametrization_->n()) =
        parametrization_->sigma1(t) / std::exp(-parametrization_->kappa1(t) * t);

    // note: the rest of the diffusion rows (if present for the aux state) is zero

    return result;
}

void IrHwStateProcess::resetCache(const Size timeSteps) const {
    cacheNotReady_drift_ = cacheNotReady_diffusion_ = true;
    timeStepsToCache_drift_ = timeStepsToCache_diffusion_ = timeSteps;
    cache_drift_.clear();
    cache_diffusion_.clear();
    parametrization_->update();
}

} // namespace QuantExt
