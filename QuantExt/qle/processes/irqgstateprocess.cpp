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

Array IrQGStateProcess::initialValues() const { return Array(size(), 0.0); }

Array IrQGStateProcess::drift(Time t, const Array& s) const {

    Matrix gamma(parametrization_->n() + 1, parametrization_->n() + 1);
    if (!gammaCache_.ready()) {
        gamma = parametrization_->gamma(t);
        gammaCache_.add(gamma, t);
    } else {
        gamma = gammaCache_.get(t);
    }

    Array kappa(parametrization_->n() + 1);
    if (!kappaCache_.ready()) {
        kappa = parametrization_->kappa(t);
        kappaCache_.add(kappa, t);
    } else {
        kappa = kappaCache_.get(t);
    }

    Array result(size());

    bool ba = evaluateBankAccount_ && measure_ == IrModel::Measure::BA;

    Array x(s.begin(), std::next(s.begin(), parametrization_->n() + 1));
    Array drift_x = -kappa * x;

    std::copy(drift_x.begin(), drift_x.end(), result.begin());

    if (ba) {
        result[parametrization_->n() + 1] = std::accumulate(s.begin(), std::next(s.begin(), parametrization_->n()),
                                                0.0) +
            DotProduct(x, gamma * x);
    }

    return result;
}

Matrix IrQGStateProcess::diffusion(Time t, const Array& s) const {

    Matrix result(size(), factors(), 0.0);

    if (!diffusionCache_.ready()) {

        auto sigma = parametrization_->sigma(t);

        for (Size i = 0; i < parametrization_->n() + 1; ++i) {
            for (Size j = 0; j < result.columns(); ++j) {
                result(i, j) = sigma(j, i);
            }
        }
        // note: the rest of the diffusion rows (if present for the aux state) is zero
        for (Size i = parametrization_->n(); i < size(); ++i) {
            for (Size j = 0; j < result.columns(); ++j) {
                result(i, j) = 0.0;
            }
        }
        diffusionCache_.add(result, t);

    } else {

        result = diffusionCache_.get(t);
    }

    // note: the rest of the diffusion rows (if present for the aux state) is zero

    return result;
}

void IrQGStateProcess::resetCache(const Size timeSteps) const {
    kappaCache_ = PathIndependentCache<Array>(timeSteps);
    gammaCache_ = PathIndependentCache<Matrix>(timeSteps);
    diffusionCache_ = PathIndependentCache<Matrix>(timeSteps);
    parametrization_->updateParametrization();
}

} // namespace QuantExt
