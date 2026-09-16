/*
  Copyright (C) 2019 Quaternion Risk Management Ltd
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

/*! \file qle/pricingengines/volatilityfromvarianceswapengine.hpp
    \brief volatility swap engine
    \ingroup engines
*/

#ifndef quantext_volatility_from_variance_swap_engine_hpp
#define quantext_volatility_from_variance_swap_engine_hpp

#include <qle/pricingengines/varianceswapgeneralreplicationengine.hpp>
#include <qle/pricingengines/varianceswapanalyticalhestonengine.hpp>

namespace QuantExt {
using namespace QuantLib;

template <typename VarianceEngine>
class VolatilityFromVarianceSwapEngine : public VarianceEngine {
public:
    using VarianceEngine::VarianceEngine;
    void calculate() const override;
};

template <typename VarianceEngine> 
void VolatilityFromVarianceSwapEngine<VarianceEngine>::calculate() const {

    VarianceEngine::calculate();

    const DiscountFactor df = this->discountingTS_->discount(this->arguments_.maturityDate);
    const Real multiplier = this->arguments_.position == Position::Long ? 1.0 : -1.0;
    const Real volatility =
        std::sqrt(QuantLib::ext::any_cast<Real>(this->results_.additionalResults.at("totalVariance")));
    const Real volatilityStrike = std::sqrt(this->arguments_.strike);

    this->results_.value = multiplier * df * this->arguments_.notional * 100.0 * (volatility - volatilityStrike);
    this->results_.additionalResults["VarianceNotional"] = this->arguments_.notional / (2.0 * 100.0 * volatilityStrike);
    this->results_.additionalResults["VegaNotional"] = this->arguments_.notional;
}

//! Replication volatility swap engine
using VolatilityFromVarianceSwapReplicationEngine = VolatilityFromVarianceSwapEngine<GeneralisedReplicatingVarianceSwapEngine>;

//! Heston analytical volatility swap engine
using VolatilityFromVarianceSwapAnalyticalHestonEngine =
    VolatilityFromVarianceSwapEngine<AnalyticalHestonVarianceSwapEngine>;

} // namespace QuantExt

#endif
