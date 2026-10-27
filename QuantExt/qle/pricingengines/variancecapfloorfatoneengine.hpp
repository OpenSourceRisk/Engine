/*
  Copyright (C) 2018 Quaternion Risk Management Ltd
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

/*! \file qle/pricingengines/variancecapfloorfatoneengine.hpp
    \brief semi-analytical fatone variance cap/floor engine
    \ingroup engines
*/

#pragma once

#include <qle/pricingengines/varianceswapbaseengine.hpp>
#include <qle/models/generichestonmodel.hpp>

#include <complex>

namespace QuantExt {
using namespace QuantLib;

//! Numerical settings for SemiAnalyticalVarianceCapFloorFatoneEngine
struct VarCapFloorFatoneSettings {
    Real integrationAccuracy = 1.0e-8;
    Size maxEvaluations = 100000;
    Real initialUpperBound = 200.0;
    Real maxUpperBound = 1.0e4;
    Real tailTolerance = 1.0e-10;
};

// Follow the same approach as in ql/experimental/varianceoption/integratedhestonvarianceoptionengine
class SemiAnalyticalVarianceCapFloorFatoneEngine : public VarianceSwapBaseEngine {
public:
    using VarCapFloorSettings = VarCapFloorFatoneSettings;

    SemiAnalyticalVarianceCapFloorFatoneEngine(const QuantLib::ext::shared_ptr<QuantLib::Index>& index,
                                               const Handle<GenericHestonModel>& model,
                                               const Handle<YieldTermStructure>& discountingTS,
                                               const VarCapFloorSettings& settings = VarCapFloorSettings(),
                                               const bool staticTodaysSpot = true,
                                               const bool generateAdditionalResults = true,
                                               const bool isVariance = true);

    void calculate() const override;

protected:
    Real calculateFutureVariance(const Date& maturity) const override;
    Real todaysSpot() const override;
    
    std::complex<Real> integratedVarianceCharacteristicFunction(Real xi, Time tStart, Time tau) const;

    Real undiscountedOptionValue(Real level, bool isCall, Real accruedIntegratedVariance, Time tStart, Time tau,
                                 Time tTotal) const;

    Handle<GenericHestonModel> model_;
    VarCapFloorSettings settings_;
};

} // namespace QuantExt
