/* -*- mode: c++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*- */

/*
 Copyright (C) 2026 AcadiaSoft Inc.
 All rights reserved.

 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License. You should have received a
 copy of the license along with this program.
 The license is also available online at <http://opensourcerisk.org>

 This program is distributed on the basis that it will form a useful
 contribution to risk analytics and model standardisation, but WITHOUT
 ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 FITNESS FOR A PARTICULAR PURPOSE. See the license for more details.
*/

#include <qle/time/futureexpirycalculator.hpp>

namespace QuantExt {

QuantLib::Date futureExpiryFromContinuationIndex(
    const QuantLib::Date& asof, QuantLib::Natural continuationIndex,
    const QuantLib::ext::shared_ptr<FutureExpiryCalculator>& expCalc,
    const std::map<QuantLib::Natural, QuantLib::Natural>& continuationMappings, const QuantLib::Calendar& calendar,
    QuantLib::Natural rollDays, bool optionExpiry) {
    QL_REQUIRE(expCalc, "futureExpiryFromContinuationIndex: need a future expiry calculator for continuation quotes.");
    QuantLib::Date result = expCalc->nextExpiry(true, asof, 0, optionExpiry);
    if (rollDays > 0) {
        QuantLib::Date roll = calendar.advance(result, -static_cast<QuantLib::Integer>(rollDays), QuantLib::Days);
        if (roll < asof) {
            result = expCalc->nextExpiry(true, asof, 1, optionExpiry);
            roll = calendar.advance(result, -static_cast<QuantLib::Integer>(rollDays), QuantLib::Days);
            QL_REQUIRE(roll > asof, "futureExpiryFromContinuationIndex: expected roll to be greater than asof.");
        }
    }

    auto it = continuationMappings.find(continuationIndex);
    QuantLib::Natural index = (it != continuationMappings.end()) ? it->second : continuationIndex;
    if (index > 1) {
        result += 1 * QuantLib::Days;
        result = expCalc->nextExpiry(true, result, index - 2, optionExpiry);
    }

    return result;
}

QuantLib::Date FutureContinuationIndexExpiryCalculator::expiryFromContinuationIndex(const QuantLib::Date& asof,
                                                                                     QuantLib::Natural continuationIndex,
                                                                                     bool optionExpiry) {
    auto key = std::make_tuple(asof, continuationIndex, optionExpiry);
    auto it = expiryCache_.find(key);
    if (it != expiryCache_.end())
        return it->second;

    QuantLib::Date result = futureExpiryFromContinuationIndex(
        asof, continuationIndex, expCalc_, optionExpiry ? continuationMappingsOption_ : continuationMappings_,
        calendar_, rollDays_, optionExpiry);
    expiryCache_[key] = result;
    return result;
}

std::vector<QuantLib::Period> FutureContinuationIndexExpiryCalculator::tenorsFromContinuationIndices(
    const QuantLib::Date& asof, const std::vector<QuantLib::Natural>& continuationIndices, bool optionExpiry) {
    std::vector<QuantLib::Period> tenors;
    tenors.reserve(continuationIndices.size());
    for (auto continuationIndex : continuationIndices) {
        tenors.push_back(
            QuantLib::Period(expiryFromContinuationIndex(asof, continuationIndex, optionExpiry) - asof, QuantLib::Days));
    }
    return tenors;
}

std::vector<QuantLib::Date> FutureContinuationIndexExpiryCalculator::expiriesFromContinuationIndices(
    const QuantLib::Date& asof, const std::vector<QuantLib::Natural>& continuationIndices, bool optionExpiry) {
    std::vector<QuantLib::Date> expiries;
    expiries.reserve(continuationIndices.size());
    for (auto continuationIndex : continuationIndices)
        expiries.push_back(expiryFromContinuationIndex(asof, continuationIndex, optionExpiry));
    return expiries;
}

} // namespace QuantExt