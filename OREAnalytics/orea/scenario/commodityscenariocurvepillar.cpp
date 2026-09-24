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
#include <orea/scenario/commodityscenariocurvepillar.hpp>
#include <ored/utilities/conventionsbasedfutureexpiry.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/conventionparsers.hpp>

#include <boost/algorithm/string/classification.hpp>
#include <boost/algorithm/string/split.hpp>
#include <boost/algorithm/string/trim.hpp>

using ore::data::FutureContinuationExpiry;
using ore::data::parsePeriod;
using QuantLib::Period;

namespace ore {
namespace analytics {

QuantLib::ext::shared_ptr<QuantExt::FutureContinuationIndexExpiryCalculator>
commodityFutureExpiryCalculatorFromConvention(const std::string& name) {
    auto [found, conv] =
        ore::data::InstrumentConventions::instance().conventions()->get(name, ore::data::Convention::Type::CommodityFuture);
    QL_REQUIRE(found, "commodityFutureExpiryCalculatorFromConvention: no convention found for commodity " << name);
    auto convention = QuantLib::ext::dynamic_pointer_cast<ore::data::CommodityFutureConvention>(conv);
    auto expCalc = QuantLib::ext::make_shared<ore::data::ConventionsBasedFutureExpiry>(*convention);
    return QuantLib::ext::make_shared<QuantExt::FutureContinuationIndexExpiryCalculator>(
        expCalc, convention->futureContinuationMappings(), convention->optionContinuationMappings(),
        convention->calendar(), 0);
}

} // namespace analytics
} // namespace ore
