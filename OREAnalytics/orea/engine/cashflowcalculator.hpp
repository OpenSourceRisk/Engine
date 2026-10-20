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

/*! \file engine/cashflowcalculator.hpp
    \brief The cube cashflow calculator interface
    \ingroup simulation
*/

#pragma once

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

//! CashflowCalculator interface
class CashflowCalculator {
public:
    virtual ~CashflowCalculator() = default;

    virtual void calculate(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                           const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                           QuantLib::ext::shared_ptr<CashflowCube>& outputCube, const Date& date, const Date& datePrev,
                           Size sample) = 0;
};

//! SimpleCashflowCalculator
class SimpleCashflowCalculator : public CashflowCalculator {
public:
    SimpleCashflowCalculator() = default;

    void calculate(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                   const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                   QuantLib::ext::shared_ptr<CashflowCube>& outputCube, const Date& date, const Date& datePrev,
                   Size sample) override;
};

} // namespace analytics
} // namespace ore
