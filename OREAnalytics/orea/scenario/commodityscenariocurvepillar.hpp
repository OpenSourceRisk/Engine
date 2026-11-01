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

/*! \file scenario/commodityscenariocurvepillar.hpp
    \brief Commodity curve pillars given either as tenors or as future continuation expiries
    \ingroup scenario
*/

#pragma once

#include <ored/configuration/conventions.hpp>
#include <ql/time/period.hpp>
#include <qle/time/futureexpirycalculator.hpp>

#include <string>
#include <variant>
#include <vector>

namespace ore {
namespace analytics {

//! A set of commodity curve pillars, given either as tenors or as future continuation expiries.
using CommodityScenarioCurvePillars =
    std::variant<std::vector<QuantLib::Period>, std::vector<QuantLib::Natural>>;

QuantLib::ext::shared_ptr<QuantExt::FutureContinuationIndexExpiryCalculator> commodityFutureExpiryCalculatorFromConvention(const std::string& name);

} // namespace analytics
} // namespace ore
