/*
 Copyright (C) 2019 Quaternion Risk Management Ltd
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

/*! \file qle/time/futureexpirycalculator.hpp
    \brief Base class for classes that perform date calculations for future contracts
*/

#ifndef quantext_future_expiry_calculator_hpp
#define quantext_future_expiry_calculator_hpp

#include <ql/errors.hpp>
#include <ql/settings.hpp>
#include <ql/shared_ptr.hpp>
#include <ql/time/calendars/nullcalendar.hpp>
#include <ql/time/date.hpp>

#include <map>

namespace QuantExt {

//! Base class for classes that perform date calculations for future contracts
class FutureExpiryCalculator {
public:
    virtual ~FutureExpiryCalculator() {}

    /*! Given  a reference date, \p referenceDate, return the expiry date of the next futures contract relative to
        the reference date.

        The \p includeExpiry parameter controls what happens when the \p referenceDate is equal to the next contract's
        expiry date. If \p includeExpiry is \c true, the contract's expiry date is returned. If \p includeExpiry is
        \c false, the next succeeding contract's expiry is returned.

        If \p forOption is \c true, the next expiry for the option contract, as opposed to the future contract, is
        returned.
    */
    virtual QuantLib::Date nextExpiry(bool includeExpiry = true, const QuantLib::Date& referenceDate = QuantLib::Date(),
                                      QuantLib::Natural offset = 0, bool forOption = false) = 0;

    /*! Given  a reference date, \p referenceDate, return the expiry date of the first futures contract prior to
        the reference date.

        The \p includeExpiry parameter controls what happens when the \p referenceDate is equal to the prior contract's
        expiry date. If \p includeExpiry is \c true, the contract's expiry date is returned. If \p includeExpiry is
        \c false, the next preceding contract's expiry is returned.

        If \p forOption is \c true, the prior expiry for the option contract, as opposed to the future contract, is
        returned.
    */
    virtual QuantLib::Date priorExpiry(bool includeExpiry = true,
                                       const QuantLib::Date& referenceDate = QuantLib::Date(),
                                       bool forOption = false) = 0;

    /*! Given a date, \p contractDate, return the future expiry date associated with that date.
        
        If the future contract has a frequency that is less than monthly, the next available future contract expiry 
        date will be returned. If \p forOption is \c true, the next available future option expiry is returned. For 
        future contracts that have a frequency that is less than monthly, the \p monthOffset parameter is ignored.
        
        If the future contract has a frequency that is monthly or greater, the contract's month and year is taken 
        to be the \p contractDate month and year, and the expiry date of the future contract that is \p monthOffset 
        number of months from that month's future contract is returned. If \p monthOffset is zero, the expiry date of 
        the future contract associated with that month and year is returned. If \p forOption is \c true, the expiry 
        date for the option contract, as opposed to the future contract, is returned.
    */
    virtual QuantLib::Date expiryDate(const QuantLib::Date& contractDate, QuantLib::Natural monthOffset = 0,
        bool forOption = false) = 0;

    /*! Given a futures (not option) expiry date, return a corresponding contract date */
    virtual QuantLib::Date contractDate(const QuantLib::Date& expiryDate) = 0;

    /*! apply a month offset to a given contract date and return the new contract date
        if the contract frequency is daily or weekly, the input contract date is not modified */
    virtual QuantLib::Date applyFutureMonthOffset(const QuantLib::Date& contractDate, QuantLib::Integer futureMonthOffset) = 0;
};

/*! Resolve a future continuation index to an explicit expiry date.

    Given a reference date \p asof and a 1-based future continuation index \p continuationIndex, return the
    corresponding future (or option, if \p optionExpiry is true) expiry date using \p expCalc. The
    \p continuationMappings may remap a continuation index to another one. If \p rollDays is positive, the first
    expiry is rolled forward when its roll date (computed on \p calendar) falls before \p asof.
*/
inline QuantLib::Date
getFutureExpiry(const QuantLib::Date& asof, QuantLib::Natural continuationIndex,
                const QuantLib::ext::shared_ptr<FutureExpiryCalculator>& expCalc,
                const std::map<QuantLib::Natural, QuantLib::Natural>& continuationMappings = {},
                const QuantLib::Calendar& calendar = QuantLib::NullCalendar(), QuantLib::Natural rollDays = 0,
                bool optionExpiry = false) {

    QL_REQUIRE(expCalc, "getFutureExpiry: need a future expiry calculator for continuation quotes.");

    QuantLib::Date result = expCalc->nextExpiry(true, asof, 0, optionExpiry);

    // Market quotes may be delivered with a given number of roll days.
    if (rollDays > 0) {
        QuantLib::Date roll = calendar.advance(result, -static_cast<QuantLib::Integer>(rollDays), QuantLib::Days);
        // Take the next expiry if the roll days mean the roll date is before asof.
        if (roll < asof) {
            result = expCalc->nextExpiry(true, asof, 1, optionExpiry);
            roll = calendar.advance(result, -static_cast<QuantLib::Integer>(rollDays), QuantLib::Days);
            QL_REQUIRE(roll > asof, "getFutureExpiry: expected roll to be greater than asof.");
        }
    }

    // The continuation index may be mapped to another one.
    auto it = continuationMappings.find(continuationIndex);
    QuantLib::Natural index = it != continuationMappings.end() ? it->second : continuationIndex;

    if (index > 1) {
        result += 1 * QuantLib::Days;
        result = expCalc->nextExpiry(true, result, index - 2, optionExpiry);
    }

    return result;
}

} // namespace QuantExt

#endif
