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

/*! \file ored/utilities/correlationmatrix.hpp
    \brief configuration class for building correlation matrices
    \ingroup utilities
*/

#pragma once

#include <ored/utilities/riskfactorbasedbuilder.hpp>

#include <ql/math/array.hpp>

#include <map>

namespace ore {
namespace data {

//! Market price of risk vector builder class
class MarketPriceOfRiskVectorBuilder : public RiskFactorBasedBuilder {
public:
    explicit MarketPriceOfRiskVectorBuilder(const std::map<RiskFactor, QuantLib::Real>& marketPriceOfRisk)
        : marketPriceOfRisk_(marketPriceOfRisk) {}

    //! Clear all data
    void reset();

    //! Build the market price of risk vector according to the information provided in \p processInfo.
    QuantLib::Array marketPriceOfRiskVector(const ProcessInfo& processInfo) const;

    //! Get the market price of risk for the factor \p f.
    QuantLib::Real getMarketPriceOfRisk(const RiskFactor& f) const;
    //@}

private:
    //! Store the market price of risk parameters
    std::map<RiskFactor, QuantLib::Real> marketPriceOfRisk_;
};

} // namespace data
} // namespace ore
