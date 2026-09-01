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

#include <qle/processes/irlgm1fbastateprocess.hpp>

#include <ql/processes/eulerdiscretization.hpp>

namespace QuantExt {

IrLgm1fBaStateProcess::IrLgm1fBaStateProcess(const QuantLib::ext::shared_ptr<IrLgm1fParametrization>& parametrization,
                                             const bool evaluateBankAccount)
    : StochasticProcess(QuantLib::ext::make_shared<QuantLib::EulerDiscretization>()), p_(parametrization),
      evaluateBankAccount_(evaluateBankAccount) {}

void IrLgm1fBaStateProcess::resetCache(const Size timeSteps) const {
    cacheNotReady_drift_ = cacheNotReady_diffusion_ = true;
    timeStepsToCache_drift_ = timeStepsToCache_diffusion_ = timeSteps;
    timeStepCache_drift_ = timeStepCache_diffusion_ = 0;
    cache_drift_.clear();
    cache_diffusion_.clear();
    p_->updateParametrization();
}

Size IrLgm1fBaStateProcess::size() const { return 1 + (evaluateBankAccount_ ? 1 : 0); }

Size IrLgm1fBaStateProcess::factors() const { return 1; }

Array IrLgm1fBaStateProcess::initialValues() const { return Array(size(), 0.0); }

Array IrLgm1fBaStateProcess::drift(Time t, const Array& s) const {
    Array res(size(), 0.0);

    if (cacheNotReady_drift_) {

        Real H = p_->H(t);
        Real alpha = p_->alpha(t);
        res[0] = -H * alpha * alpha;

        if (timeStepsToCache_drift_ > 0) {
            cache_drift_.push_back(res);
            if (cache_drift_.size() == timeStepsToCache_drift_)
                cacheNotReady_drift_ = false;
        }

    } else {
        res = cache_drift_[timeStepCache_drift_++];
        if (timeStepCache_drift_ == timeStepsToCache_drift_)
            timeStepCache_drift_ = 0;
    }

    return res;
}

Matrix IrLgm1fBaStateProcess::diffusion(Time t, const Array& x) const {
    if (cacheNotReady_diffusion_) {
        Matrix tmp = diffusionImpl(t, x);
        if (timeStepsToCache_diffusion_ > 0) {
            cache_diffusion_.push_back(tmp);
            if (cache_diffusion_.size() == timeStepsToCache_diffusion_)
                cacheNotReady_diffusion_ = false;
        }
        return tmp;
    } else {
        Matrix tmp = cache_diffusion_[timeStepCache_diffusion_++];
        if (timeStepCache_diffusion_ == timeStepsToCache_diffusion_)
            timeStepCache_diffusion_ = 0;
        return tmp;
    }
}

Matrix IrLgm1fBaStateProcess::diffusionImpl(Time t, const Array&) const {
    Matrix res(size(), factors());
    Real alpha = p_->alpha(t);
    res(0, 0) = alpha;
    if (evaluateBankAccount_) {
        Real H = p_->H(t);
        res(1, 0) = H * alpha;
    }
    return res;
}

} // namespace QuantExt
