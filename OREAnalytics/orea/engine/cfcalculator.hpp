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

/*! \file engine/cfcalculator.hpp
    \brief The cube cf calculator interface
    \ingroup simulation
*/

#pragma once

#include <orea/cube/npvcube.hpp>
#include <orea/cube/cashflowcube.hpp>
#include <orea/simulation/simmarket.hpp>

#include <ored/portfolio/cashflowutils.hpp>
#include <ored/portfolio/portfolio.hpp>
#include <ored/utilities/dategrid.hpp>

namespace ore {
namespace analytics {

using ore::data::Trade;
using QuantLib::Date;
using QuantLib::Real;
using QuantLib::Size;

//! CfCalculator interface
class CfCalculator {
public:
    virtual ~CfCalculator() = default;

    virtual void calculate(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                           const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                           QuantLib::ext::shared_ptr<CashflowCube>& outputCube, const Date& date, Size dateIndex,
                           Size sample) = 0;

    virtual void calculateT0(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                             const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                             QuantLib::ext::shared_ptr<CashflowCube>& outputCube) = 0;

    // called once before the valuation engine run
    virtual void init(const QuantLib::ext::shared_ptr<Portfolio>& portfolio,
                      const QuantLib::ext::shared_ptr<SimMarket>& simMarket) = 0;

    // called after each scenario update before the calculators are run
    virtual void initScenario() = 0;
};

//! SimpleCfCalculator
class SimpleCfCalculator : public CfCalculator {
public:
    SimpleCfCalculator() = default;

    void calculate(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                   const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                   QuantLib::ext::shared_ptr<CashflowCube>& outputCube, const Date& date, Size dateIndex,
                   Size sample) override;

    void calculateT0(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                     const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                     QuantLib::ext::shared_ptr<CashflowCube>& outputCube) override;

    void init(const QuantLib::ext::shared_ptr<Portfolio>& portfolio,
              const QuantLib::ext::shared_ptr<SimMarket>& simMarket) override;
    void initScenario() override;
};

} // namespace analytics
} // namespace ore
