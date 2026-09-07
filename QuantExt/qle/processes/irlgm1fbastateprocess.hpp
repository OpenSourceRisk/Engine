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

/*! \file irlgm1fbastateprocess.hpp
    \brief ir LGM 1f model state process in BA measure
    \ingroup processes
*/

#pragma once

#include <ql/stochasticprocess.hpp>
#include <qle/models/irlgm1fparametrization.hpp>

namespace QuantExt {
using namespace QuantLib;

class IrLgm1fBaStateProcess : public StochasticProcess {
public:
    IrLgm1fBaStateProcess(const QuantLib::ext::shared_ptr<IrLgm1fParametrization>& parametrization,
                          const bool evaluateBankAccount);

    Size size() const override;
    Size factors() const override;
    Array initialValues() const override;
    Array drift(Time t, const Array& s) const override;
    Matrix diffusion(Time t, const Array& s) const override;

    // enables and resets the cache, once enabled the simulated times must stay the stame
    void resetCache(const Size timeSteps) const;

private:
    Matrix diffusionImpl(Time t, const Array& s) const;

    QuantLib::ext::shared_ptr<IrLgm1fParametrization> p_;
    bool evaluateBankAccount_;

    mutable bool cacheNotReady_drift_ = true;
    mutable bool cacheNotReady_diffusion_ = true;
    mutable Size timeStepsToCache_drift_ = 0;
    mutable Size timeStepsToCache_diffusion_ = 0;
    mutable Size timeStepCache_drift_ = 0;
    mutable Size timeStepCache_diffusion_ = 0;
    mutable std::vector<Array> cache_drift_;
    mutable std::vector<Matrix> cache_diffusion_;
};

} // namespace QuantExt
