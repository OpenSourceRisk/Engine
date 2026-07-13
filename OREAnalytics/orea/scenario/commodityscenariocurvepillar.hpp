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

class CommodityFutureExpiryCalculator {
public:
    explicit CommodityFutureExpiryCalculator(QuantLib::ext::shared_ptr<ore::data::CommodityFutureConvention> convention);

    explicit CommodityFutureExpiryCalculator(const std::string& commodityName);
    
    std::vector<QuantLib::Date> dates(const std::vector<int>& continuationIndices, const QuantLib::Date& referenceDate) const {
        std::vector<QuantLib::Date> pillarDates;
        std::transform(continuationIndices.begin(), continuationIndices.end(), std::back_inserter(pillarDates),
                       [&referenceDate, this](QuantLib::Natural index) {
                           auto it = expiryCache_.find(referenceDate);
                            if (it != expiryCache_.end()) {
                                auto it2 = it->second.find(index);
                                if (it2 != it->second.end()) {
                                    return it2->second;
                                }
                                auto expiry = QuantExt::getFutureExpiry(referenceDate, index, expCalc_);
                                it->second.insert({index, expiry});
                                return expiry;
                            }
                            QuantLib::Date expiry = QuantExt::getFutureExpiry(referenceDate, index, expCalc_);
                            std::map<int, QuantLib::Date> indexMap {{index, expiry}};
                            expiryCache_.insert({referenceDate, indexMap});
                            return expiry;
                       });
        return pillarDates;
    }

    std::vector<QuantLib::Period> periods(const std::vector<int>& continuationIndices, const QuantLib::Date& referenceDate) const {
        std::vector<QuantLib::Date> pillarDates = dates(continuationIndices, referenceDate);
        std::vector<QuantLib::Period> periods;
        std::transform(
            pillarDates.begin(), pillarDates.end(), std::back_inserter(periods),
            [&referenceDate](const QuantLib::Date& d) { return QuantLib::Period(d - referenceDate, QuantLib::Days); });
        return periods;
    }
    const QuantLib::ext::shared_ptr<ore::data::CommodityFutureConvention>& convention() const { return convention_; }
    const QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator>& expiryCalculator() const { return expCalc_; }

private:
    QuantLib::ext::shared_ptr<ore::data::CommodityFutureConvention> convention_;
    QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator> expCalc_;
    mutable std::map<QuantLib::Date, std::map<int, QuantLib::Date>> expiryCache_;
};

//! A set of commodity curve pillars, given either as tenors or as future continuation expiries.
using CommodityScenarioCurvePillars =
    std::variant<std::vector<QuantLib::Period>, std::vector<int>>;
    
    std::vector<QuantLib::Period> commodityCurveExpiriesToPeriod(const CommodityScenarioCurvePillars& expiries,
                                                             const QuantLib::Date& referenceDate, CommodityFutureExpiryCalculator& expiryCalculator);
} // namespace analytics
} // namespace ore
