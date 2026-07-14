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

#include <ored/utilities/commodity.hpp>
#include <ored/utilities/log.hpp>

using namespace QuantLib;

namespace ore {
namespace data {

Date commodityFutureExpiryFromExpiry(const Date& asof, const QuantLib::ext::shared_ptr<Expiry>& expiry,
                                     const Calendar& calendar,
                                     const QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator>& expCalc,
                                     const QuantLib::ext::shared_ptr<CommodityFutureConvention>& convention,
                                     Natural rollDays, bool optionExpiry) {

    Date result;

    if (auto expiryDate = QuantLib::ext::dynamic_pointer_cast<ExpiryDate>(expiry)) {
        result = expiryDate->expiryDate();
    } else if (auto expiryPeriod = QuantLib::ext::dynamic_pointer_cast<ExpiryPeriod>(expiry)) {
        // We may need more conventions here eventually.
        result = calendar.adjust(asof + expiryPeriod->expiryPeriod());
    } else if (auto fcExpiry = QuantLib::ext::dynamic_pointer_cast<FutureContinuationExpiry>(expiry)) {

        QL_REQUIRE(expCalc,
                   "commodityFutureExpiryFromExpiry: need a future expiry calculator for continuation quotes.");
        QL_REQUIRE(convention, "commodityFutureExpiryFromExpiry: need a future convention for continuation quotes.");
        DLOG("Future option continuation expiry is " << *fcExpiry);
        result = QuantExt::commodityFutureExpiryFromContinuationIndex(
            asof, fcExpiry->expiryIndex(), expCalc,
            optionExpiry ? convention->optionContinuationMappings() : convention->futureContinuationMappings(),
            calendar, rollDays, optionExpiry);

        DLOG("Expiry date corresponding to continuation expiry, " << *fcExpiry << ", is " << io::iso_date(result)
                                                                  << ".");

    } else {
        QL_FAIL("commodityFutureExpiryFromExpiry: cannot determine expiry type.");
    }

    return result;
}

Date commodityFutureExpiryFromExpiryString(const Date& asof, const std::string& strExpiry, const Calendar& calendar,
                                           const QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator>& expCalc,
                                           const QuantLib::ext::shared_ptr<CommodityFutureConvention>& convention,
                                           Natural rollDays, bool optionExpiry) {
    return commodityFutureExpiryFromExpiry(asof, parseExpiry(strExpiry), calendar, expCalc, convention, rollDays,
                                           optionExpiry);
}

} // namespace data
} // namespace ore
