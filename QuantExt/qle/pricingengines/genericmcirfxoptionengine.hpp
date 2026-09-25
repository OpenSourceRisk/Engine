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
class IrModel;
class FxModel;
class MultiPathVariateGeneratorBase;

class GenericMcIrFxOptionEngine : public GenericEngine<VanillaOption::arguments, VanillaOption::results> {
public:
    GenericMcIrFxOptionEngine(ext::shared_ptr<IrModel> r, const ext::shared_ptr<IrModel> q, ext::shared_ptr<FxModel> fx,
                              Matrix correlation, Size mcSamples = 1 << 13, Size timeStepsPerYear = 24,
                              std::set<Date> expiries = {}, Real minObsTimeCutoff = 0.0);

    void update() override;
    void calculate() const override;

private:
    void init() const;

    Real time(const Date& d) const;
    void populatePaths() const;

    ext::shared_ptr<IrModel> r_, q_;
    ext::shared_ptr<FxModel> fx_;
    ext::shared_ptr<Parametrization> p_r_, p_q_, p_fx_;
    Matrix correlation_;
    Size mcSamples_ = 1 << 13;
    Size timeStepsPerYear_ = 24;
    std::set<Date> expiries_;
    Real minObsTimeCutoff_ = 0.0;

    ext::shared_ptr<CrossAssetModel> model_;
    ext::shared_ptr<CrossAssetStateProcess> process_;

    mutable ext::shared_ptr<MultiPathVariateGeneratorBase> varGen_;
    mutable std::unique_ptr<TimeGrid> timeGrid_;
    mutable std::vector<Size> expiryIndices_;
    mutable Size startIndex_ = 0;
    mutable std::vector<RandomVariable> startValue_;
    mutable bool cacheDirty_ = true;
    mutable std::vector<RandomVariable> fxRate_;
    mutable std::vector<RandomVariable> numeraire_;
};

} // namespace QuantExt
