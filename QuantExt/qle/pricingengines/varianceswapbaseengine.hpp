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

/*! \file qle/pricingengines/varianceswapbaseengine.hpp
    \brief variance swap base engine
    \ingroup engines
*/

#pragma once

#include <qle/instruments/varianceswap.hpp>
#include <ql/termstructures/yieldtermstructure.hpp>
#include <ql/index.hpp>

namespace QuantExt {
using namespace QuantLib;

class VarianceSwapBaseEngine : public QuantExt::VarianceSwap2::engine {
public:
    VarianceSwapBaseEngine(const QuantLib::ext::shared_ptr<QuantLib::Index>& index,
                           const Handle<YieldTermStructure>& discountingTS, const bool staticTodaysSpot = true,
                           const bool generateAdditionalResults = true);

    void calculate() const override;

protected:
    Real calculateAccruedVariance(const Calendar& jointCal) const;
    virtual Real calculateFutureVariance(const Date& maturity) const = 0;
    virtual Real calculateConvexityAdjustment(const Real variance) const;
    virtual Real todaysSpot() const = 0;

    // For capfloor only
    virtual Real undiscountedOptionValue(Real level, bool isCall, Real accruedIntegratedVariance, Time tStart, Time tau,
                                         Time tTotal) const;

    QuantLib::ext::shared_ptr<Index> index_;
    Handle<YieldTermStructure> discountingTS_;
    bool staticTodaysSpot_;
    bool generateAdditionalResults_;

    mutable Real cachedTodaysSpot_ = Null<Real>();
};

} // namespace QuantExt
