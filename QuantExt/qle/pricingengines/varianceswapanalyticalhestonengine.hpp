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

/*! \file qle/pricingengines/varianceswapanalyticalhestonengine.hpp
    \brief analytical heston variance swap engine
    \ingroup engines
*/

#pragma once

#include <qle/pricingengines/varianceswapbaseengine.hpp>
#include <qle/models/generichestonmodel.hpp>

namespace QuantExt {
using namespace QuantLib;

class AnalyticalHestonVarianceSwapEngine : public VarianceSwapBaseEngine {
public:
    AnalyticalHestonVarianceSwapEngine(const QuantLib::ext::shared_ptr<QuantLib::Index>& index,
                                       const Handle<GenericHestonModel>& model,
                                       const Handle<YieldTermStructure>& discountingTS,
                                       const bool staticTodaysSpot = true, const bool generateAdditionalResults = true);

protected:
    Real calculateFutureVariance(const Date& maturity) const override;
    Real todaysSpot() const override;

    Handle<GenericHestonModel> model_;
};

class SemiAnalyticalHestonVolatilitySwapEngine : public VarianceSwapBaseEngine {
public:
    SemiAnalyticalHestonVolatilitySwapEngine(const QuantLib::ext::shared_ptr<QuantLib::Index>& index,
                                             const Handle<GenericHestonModel>& model,
                                             const Handle<YieldTermStructure>& discountingTS,
                                             const bool staticTodaysSpot = true,
                                             const bool generateAdditionalResults = true);

    void calculate() const override;

protected:
    // Return vol not var
    Real calculateFutureVariance(const Date& maturity) const override;
    Real todaysSpot() const override;

    Handle<GenericHestonModel> model_;
};

} // namespace QuantExt
