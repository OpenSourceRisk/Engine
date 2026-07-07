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

Date getCommodityOptionExpiry(const Date& asof, const QuantLib::ext::shared_ptr<Expiry>& expiry,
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

        QL_REQUIRE(expCalc, "getCommodityOptionExpiry: need a future expiry calculator for continuation quotes.");
        QL_REQUIRE(convention, "getCommodityOptionExpiry: need a future convention for continuation quotes.");
        DLOG("Future option continuation expiry is " << *fcExpiry);

        result = expCalc->nextExpiry(true, asof, 0, optionExpiry);
        TLOG("getCommodityOptionExpiry: next option expiry relative to " << io::iso_date(asof) << " is "
                                                                         << io::iso_date(result) << ".");

        // Market quotes may be delivered with a given number of roll days.
        if (rollDays > 0) {
            Date roll = calendar.advance(result, -static_cast<Integer>(rollDays), Days);
            TLOG("getCommodityOptionExpiry: roll days is " << rollDays << " giving a roll date " << io::iso_date(roll)
                                                           << ".");
            // Take the next option expiry if the roll days means the roll date is before asof.
            if (roll < asof) {
                result = expCalc->nextExpiry(true, asof, 1, optionExpiry);
                roll = calendar.advance(result, -static_cast<Integer>(rollDays), Days);
                QL_REQUIRE(roll > asof, "getCommodityOptionExpiry: expected roll to be greater than asof.");
                TLOG("getCommodityOptionExpiry: roll date " << io::iso_date(roll) << " is less than asof "
                                                            << io::iso_date(asof) << " so take next option expiry "
                                                            << io::iso_date(result));
            }
        }

        TLOG("getCommodityOptionExpiry: first option expiry is " << io::iso_date(result) << ".");

        Natural fcIndex = fcExpiry->expiryIndex();

        // The option continuation expiry may be mapped to another one.
        const auto& ocm = convention->optionContinuationMappings();
        auto it = ocm.find(fcIndex);
        fcIndex = it != ocm.end() ? it->second : fcIndex;

        if (fcIndex > 1) {
            result += 1 * Days;
            result = expCalc->nextExpiry(true, result, fcIndex - 2, optionExpiry);
        }

        DLOG("Expiry date corresponding to continuation expiry, " << *fcExpiry << ", is " << io::iso_date(result)
                                                                  << ".");

    } else {
        QL_FAIL("getCommodityOptionExpiry: cannot determine expiry type.");
    }

    return result;
}

Date getCommodityOptionExpiry(const Date& asof, const std::string& strExpiry, const Calendar& calendar,
                              const QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator>& expCalc,
                              const QuantLib::ext::shared_ptr<CommodityFutureConvention>& convention,
                              Natural rollDays, bool optionExpiry) {
    return getCommodityOptionExpiry(asof, parseExpiry(strExpiry), calendar, expCalc, convention, rollDays, optionExpiry);
}

} // namespace data
} // namespace ore
