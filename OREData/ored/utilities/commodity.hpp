/*
 Copyright (C) 2026 AcadiaSoft Inc.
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

/*! \file ored/utilities/commodity.hpp
    \brief Utility functions for commodity market data processing
    \ingroup utilities
*/

#pragma once

#include <ored/configuration/conventions.hpp>
#include <ored/marketdata/expiry.hpp>
#include <qle/time/futureexpirycalculator.hpp>

#include <ql/time/calendar.hpp>
#include <ql/types.hpp>

#include <string>

namespace ore {
namespace data {

//! Resolve an commodity option expiry to an explicit QuantLib::Date.
QuantLib::Date commodityFutureExpiryFromExpiry(
    const QuantLib::Date& asof,
    const QuantLib::ext::shared_ptr<Expiry>& expiry,
    const QuantLib::Calendar& calendar,
    const QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator>& expCalc,
    const QuantLib::ext::shared_ptr<CommodityFutureConvention>& convention,
    QuantLib::Natural rollDays,
    bool optionExpiry = true);

//! Parses strExpiry into an Expiry and convert to an explicit QuantLib::Date.
QuantLib::Date commodityFutureExpiryFromExpiryString(
    const QuantLib::Date& asof,
    const std::string& strExpiry,
    const QuantLib::Calendar& calendar,
    const QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator>& expCalc,
    const QuantLib::ext::shared_ptr<CommodityFutureConvention>& convention,
    QuantLib::Natural rollDays,
    bool optionExpiry = true);

} // namespace data
} // namespace ore
