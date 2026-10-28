/*
 Copyright (C) 2023 Quaternion Risk Management Ltd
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

#pragma once

#include <ored/marketdata/inmemoryloader.hpp>
#include <ored/marketdata/adjustmentfactors.hpp>

namespace ore {
namespace data {

//! A class that takes unadjusted market data and a set of adjustment factors and returns adjusted data.
class AdjustedInMemoryLoader : public InMemoryLoader {
public:
    explicit AdjustedInMemoryLoader(const AdjustmentFactors& factors) : factors_(factors) {}

    //! \name InMemoryLoader interface
    //@{
    void add(QuantLib::Date date, const std::string& name, QuantLib::Real value, bool overwrite = false) override;
    void addFixing(QuantLib::Date date, const std::string& name, QuantLib::Real value) override;
    //@}

    // Return the adjustment factors.
    AdjustmentFactors adjustmentFactors() const { return factors_; }

private:
    AdjustmentFactors factors_;
};

} // namespace data
} // namespace ore
