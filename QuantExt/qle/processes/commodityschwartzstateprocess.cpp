/*
 Copyright (C) 2022 Quaternion Risk Management Ltd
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

#include <qle/processes/commodityschwartzstateprocess.hpp>

#include <ql/processes/eulerdiscretization.hpp>

namespace QuantExt {

CommoditySchwartzStateProcess::CommoditySchwartzStateProcess(
    const QuantLib::ext::shared_ptr<CommoditySchwartzParametrization>& parametrization,
    const CommoditySchwartzModel::Discretization discretization)
    : StochasticProcess1D(discretization == CommoditySchwartzModel::Discretization::Euler
                              ? QuantLib::ext::make_shared<EulerDiscretization>()
                              : QuantLib::ext::static_pointer_cast<StochasticProcess1D::discretization>(
                                    QuantLib::ext::make_shared<ExactDiscretization>(parametrization))),
      p_(parametrization) {}

Real CommoditySchwartzStateProcess::drift(Time t, Real x0) const {
    if (p_->driftFreeState())
        return 0.0;
    Real kappa;
    if (!driftCache_.ready()) {
        kappa = p_->kappaParameter();
        driftCache_.add(kappa, t);
    } else {
        kappa = driftCache_.get(t);
    }
    return -x0 * kappa;
}

Real CommoditySchwartzStateProcess::diffusion(Time t, Real) const {
    Real result;
    if (!diffusionCache_.ready()) {
        result = p_->sigma(t);
        diffusionCache_.add(result, t);
    } else {
        result = diffusionCache_.get(t);
    }
    return result;
}

void CommoditySchwartzStateProcess::resetCache(Size timeSteps) const {
    driftCache_ = PathIndependentCache<Real>(timeSteps);
    diffusionCache_ = PathIndependentCache<Real>(timeSteps);
    if (auto exact = QuantLib::ext::dynamic_pointer_cast<ExactDiscretization>(discretization_))
        exact->resetCache(timeSteps);
    p_->updateParametrization();
}

void CommoditySchwartzStateProcess::ExactDiscretization::resetCache(Size timeSteps) const {
    driftCache_ = PathIndependentCache<Real>(timeSteps);
    diffusionCache_ = PathIndependentCache<Real>(timeSteps);
}

Real CommoditySchwartzStateProcess::ExactDiscretization::drift(const StochasticProcess1D& p, Time t, Real x0,
                                                               Time dt) const {
    if (p_->driftFreeState())
        return 0.0;
    else {
        Real coefficient;
        if (!driftCache_.ready()) {
            coefficient = exp(-p_->kappaParameter() * dt) - 1.0;
            driftCache_.add(coefficient, t, dt);
        } else {
            coefficient = driftCache_.get(t, dt);
        }
        return x0 * coefficient;
    }
}

Real CommoditySchwartzStateProcess::ExactDiscretization::variance(const StochasticProcess1D& p, Time t0, Real x0,
                                                                  Time dt) const {
    const Real stdDev = diffusion(p, t0, x0, dt);
    return stdDev * stdDev;
}

Real CommoditySchwartzStateProcess::ExactDiscretization::diffusion(const StochasticProcess1D& p, Time t0, Real x0,
                                                                   Time dt) const {
    Real result;
    if (!diffusionCache_.ready()) {
        Real variance;
        if (p_->driftFreeState()) {
            variance = p_->variance(t0 + dt) - p_->variance(t0);
        } else {
            const Real kappa = p_->kappaParameter();
            const Real sigma = p_->sigmaParameter();
            variance = sigma * sigma * (1.0 - std::exp(-2.0 * kappa * dt)) / (2.0 * kappa);
        }
        result = std::sqrt(variance);
        diffusionCache_.add(result, t0, dt);
    } else {
        result = diffusionCache_.get(t0, dt);
    }
    return result;
}

} // namespace QuantExt
