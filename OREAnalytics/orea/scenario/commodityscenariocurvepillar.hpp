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

class CommodityFutureContinuationPillars {
public:
    CommodityFutureContinuationPillars(const std::vector<QuantLib::Natural>& continuationIndices,
                                       QuantLib::ext::shared_ptr<ore::data::CommodityFutureConvention> convention);

    CommodityFutureContinuationPillars(const std::string& listOfContinuationIndices,
                                       QuantLib::ext::shared_ptr<ore::data::CommodityFutureConvention> convention);

    std::string toString() const;

    std::vector<QuantLib::Date> dates(const QuantLib::Date& referenceDate) const {
        std::vector<QuantLib::Date> pillarDates;
        std::transform(continuationIndices_.begin(), continuationIndices_.end(), std::back_inserter(pillarDates),
                       [&referenceDate, this](QuantLib::Natural index) {
                           return QuantExt::getFutureExpiry(referenceDate, index, expCalc_);
                       });
        return pillarDates;
    }

    std::vector<QuantLib::Period> periods(const QuantLib::Date& referenceDate) const {
        std::vector<QuantLib::Date> pillarDates = dates(referenceDate);
        std::vector<QuantLib::Period> periods;
        std::transform(
            pillarDates.begin(), pillarDates.end(), std::back_inserter(periods),
            [&referenceDate](const QuantLib::Date& d) { return QuantLib::Period(d - referenceDate, QuantLib::Days); });
        return periods;
    }

    const std::vector<QuantLib::Natural>& continuationIndices() const { return continuationIndices_; }
    const QuantLib::ext::shared_ptr<ore::data::CommodityFutureConvention>& convention() const { return convention_; }
    const QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator>& expiryCalculator() const { return expCalc_; }

private:
    QuantLib::ext::shared_ptr<ore::data::CommodityFutureConvention> convention_;
    QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator> expCalc_;
    std::vector<QuantLib::Natural> continuationIndices_;
};

//! A set of commodity curve pillars, given either as tenors or as future continuation expiries.
using CommodityScenarioCurvePillars =
    std::variant<std::vector<QuantLib::Period>, CommodityFutureContinuationPillars>;

std::vector<QuantLib::Period> commodityCurveExpiriesToPeriod(const CommodityScenarioCurvePillars& expiries,
                                                             const QuantLib::Date& referenceDate);

} // namespace analytics
} // namespace ore
