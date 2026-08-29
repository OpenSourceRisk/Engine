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

/*! \file genericmcirfxoptionengine.hpp
    \brief MC engine for option pricing in (IrModel, IrModel, FxModel) - model
*/

#pragma once

#include <qle/math/randomvariable.hpp>

#include <ql/instruments/vanillaoption.hpp>

namespace QuantExt {
using namespace QuantLib;

class CrossAssetModel;
class CrossAssetStateProcess;
class Parametrization;

class GenericMcIrFxOptionEngine : public GenericEngine<VanillaOption::arguments, VanillaOption::results> {
public:
    GenericMcIrFxOptionEngine(ext::shared_ptr<IrModel> r, const ext::shared_ptr<IrModel> q, ext::shared_ptr<FxModel> fx,
                              Matrix correlation, Size mcSamples = 1 << 13, Size timeStepsPerYear = 24);

    /* If set, the assumption is that the stochastic process up to the given time does not change. This
       can be used to speed up the calculation if such a time is known, e.g. when bootstrapping volatilities. */
    void setMinObsTimeCutoff(Real t);

    /* If cached expiries are set, mc paths are calculated (once) and reused for pricing of options matching
       one of the cached expiries. If the option expiry does not match one of the cached expiries, the cached
       expiries are updated to the expiry of the new option. The cached mc paths are used until resetCache()
       is called, i.e. it is important to call resetCache() when the underlying model parameters change. 
       For example, during calibration, resetCache() should be called whenever CalibratedModel::generateArguments()
       is executed. */
    void setCachedExpiries(std::set<Date> expiries) const;
    void resetCache() const;

    void update() override;
    void calculate() const override;

private:
    void calculateStartValue() const;
    void populatePaths() const;
    Real time(const Date& d) const;

    ext::shared_ptr<IrModel> r_, q_;
    ext::shared_ptr<FxModel> fx_;
    ext::shared_ptr<Parametrization> p_r_, p_q_, p_fx_;
    Matrix correlation_;

    Size mcSamples_;
    Size timeStepsPerYear_;

    Real minObsTimeCutoff_ = 0.0;
    
    mutable ext::shared_ptr<CrossAssetModel> model_;
    mutable ext::shared_ptr<CrossAssetStateProcess> process_;
    mutable std::vector<RandomVariable> startValue_;
    mutable std::vector<RandomVariable> fxRate_;
    mutable std::vector<RandomVariable> numeraire_;

    mutable std::set<Date> expiries_;
    mutable bool cacheDirty_ = false;
};

} // namespace QuantExt
