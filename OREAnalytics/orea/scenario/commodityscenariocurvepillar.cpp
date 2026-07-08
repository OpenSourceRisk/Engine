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

CommodityFutureContinuationPillars::CommodityFutureContinuationPillars(
    const std::vector<QuantLib::Natural>& continuationIndices,
    QuantLib::ext::shared_ptr<ore::data::CommodityFutureConvention> convention)
    : convention_(convention), continuationIndices_(continuationIndices) {
    QL_REQUIRE(convention_ != nullptr, "CommodityFutureContinuationPillar   : convention must not be null");
    expCalc_ = QuantLib::ext::make_shared<ore::data::ConventionsBasedFutureExpiry>(*convention_);
}

CommodityFutureContinuationPillars::CommodityFutureContinuationPillars(
    const std::string& listOfContinuationIndices,
    QuantLib::ext::shared_ptr<ore::data::CommodityFutureConvention> convention)
    : convention_(convention) {
    QL_REQUIRE(convention_ != nullptr, "CommodityFutureContinuationPillars: convention must not be null");
    expCalc_ = QuantLib::ext::make_shared<ore::data::ConventionsBasedFutureExpiry>(*convention_);
    // Parse the list of continuation indices from the string
    std::vector<std::string> tokens;
    boost::split(tokens, listOfContinuationIndices, boost::is_any_of(","));
    continuationIndices_.reserve(tokens.size());
    for (const auto& token : tokens) {
        if (!token.empty() && token.at(0) == 'c') {
            continuationIndices_.push_back(std::stoul(token.substr(1)));
        } else {
            QL_FAIL("CommodityFutureContinuationPillars: invalid continuation index '"
                    << token << "', need to be of the form cN where N is a non-negative integer");
        }
    }
}

std::string CommodityFutureContinuationPillars::toString() const {
    std::string str;
    for (const auto& e : continuationIndices_) {
        if (!str.empty())
            str += ",";
        str += "c" + std::to_string(e);
    }
    return str;
}

std::vector<QuantLib::Period> commodityCurveExpiriesToPeriod(const CommodityScenarioCurvePillars& expiries,
                                                             const QuantLib::Date& referenceDate) {
    if (auto p = std::get_if<std::vector<Period>>(&expiries)) {
        return *p;
    } else if (auto f = std::get_if<CommodityFutureContinuationPillars>(&expiries)) {
        return f->periods(referenceDate);
    } else {
        QL_FAIL("commodityCurveExpiriesToPeriod: unexpected variant type");
    }
}

} // namespace analytics
} // namespace ore
