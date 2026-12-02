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

/*! \file irlgm1fstateprocess.hpp
    \brief ir LGM 1f model state process
    \ingroup processes
*/

#ifndef quantext_irlgm1f_stateprocess_hpp
#define quantext_irlgm1f_stateprocess_hpp

#include <ql/stochasticprocess.hpp>
#include <ql/processes/pathindependentcache.hpp>
#include <qle/models/irlgm1fparametrization.hpp>

namespace QuantExt {
using namespace QuantLib;

//! Ir Lgm 1f State Process
/*! \ingroup processes
 */
class IrLgm1fStateProcess : public StochasticProcess1D {
public:
    IrLgm1fStateProcess(const QuantLib::ext::shared_ptr<IrLgm1fParametrization>& parametrization);
    //! \name StochasticProcess interface
    //@{
    Real x0() const override;
    Real drift(Time t, Real x) const override;
    Real diffusion(Time t, Real x) const override;
    Real expectation(Time t0, Real x0, Time dt) const override;
    Real stdDeviation(Time t0, Real x0, Time dt) const override;
    Real variance(Time t0, Real x0, Time dt) const override;
    void resetCache(const Size timeSteps) const override;
    //@}
private:
    const QuantLib::ext::shared_ptr<IrLgm1fParametrization> p_;
    mutable PathIndependentCache<Real> diffusionCache_;
};

// inline

inline Real IrLgm1fStateProcess::x0() const { return 0.0; }

inline Real IrLgm1fStateProcess::drift(Time, Real) const { return 0.0; }

inline Real IrLgm1fStateProcess::diffusion(Time t, Real) const {
    Real tmp;
    if (!diffusionCache_.ready()) {
        tmp = p_->alpha(t);
        diffusionCache_.add(tmp, t);
    } else {
        tmp = diffusionCache_.get(t);
    }
    return tmp;
}

inline Real IrLgm1fStateProcess::expectation(Time, Real x0, Time) const { return x0; }

inline Real IrLgm1fStateProcess::variance(Time t0, Real, Time dt) const {
    Real tmp;
    if (!diffusionCache_.ready()) {
        tmp = p_->zeta(t0 + dt) - p_->zeta(t0);
        diffusionCache_.add(tmp, t0, dt);
    } else {
        tmp = diffusionCache_.get(t0,dt);
    }
    return tmp;
}

inline Real IrLgm1fStateProcess::stdDeviation(Time t0, Real x0, Time dt) const {
    return std::sqrt(variance(t0, x0, dt));
}

inline void IrLgm1fStateProcess::resetCache(const Size timeSteps) const {
    diffusionCache_ = PathIndependentCache<Real>(timeSteps);
    p_->updateParametrization();
}

} // namespace QuantExt

#endif
