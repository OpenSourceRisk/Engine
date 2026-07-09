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
#include <ored/utilities/parsers.hpp>

#include <boost/algorithm/string/classification.hpp>
#include <boost/algorithm/string/split.hpp>
#include <boost/algorithm/string/trim.hpp>

using ore::data::FutureContinuationExpiry;
using ore::data::parsePeriod;
using QuantLib::Period;

namespace ore {
namespace analytics {

CommodityFutureExpiryCalculator::CommodityFutureExpiryCalculator(
    QuantLib::ext::shared_ptr<ore::data::CommodityFutureConvention> convention)
    : convention_(convention) {
    QL_REQUIRE(convention_ != nullptr, "CommodityFutureExpiryCalculator   : convention must not be null");
    expCalc_ = QuantLib::ext::make_shared<ore::data::ConventionsBasedFutureExpiry>(*convention_);
}

CommodityFutureExpiryCalculator::CommodityFutureExpiryCalculator(const std::string& commodityName) {
    auto [found, conv] = InstrumentConventions::instance().conventions()->get(
        commodityName, ore::data::Convention::Type::CommodityFuture);
    QL_REQUIRE(found, "CommodityFutureExpiryCalculator: no convention found for commodity " << commodityName);
    convention_ = QuantLib::ext::dynamic_pointer_cast<ore::data::CommodityFutureConvention>(conv);
    expCalc_ = QuantLib::ext::make_shared<ore::data::ConventionsBasedFutureExpiry>(*convention_);
}

std::vector<QuantLib::Period> commodityCurveExpiriesToPeriod(const CommodityScenarioCurvePillars& expiries,
                                                             const QuantLib::Date& referenceDate,
                                                             CommodityFutureExpiryCalculator& expiryCalculator) {
    if (auto p = std::get_if<std::vector<Period>>(&expiries)) {
        return *p;
    } else if (auto f = std::get_if<std::vector<int>>(&expiries)) {
        return expiryCalculator.periods(*f, referenceDate);
    } else {
        QL_FAIL("commodityCurveExpiriesToPeriod: unexpected variant type");
    }
}
} // namespace analytics
} // namespace ore
