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

/*! \file qle/time/fxdategeneration.hpp
    \brief helper functions and structures for FX date generation
*/
#pragma once

#include <ql/currency.hpp>
#include <ql/optional.hpp>
#include <ql/time/calendar.hpp>
#include <ql/time/date.hpp>

#include <ostream>
#include <string>
#include <vector>

namespace QuantExt {

class FxCurrencySettlementRule {
public:
    FxCurrencySettlementRule(QuantLib::Currency ccy, QuantLib::Natural lag, QuantLib::Calendar cal,
        bool delaysIfIntervening);

    const QuantLib::Currency& currency() const;
    QuantLib::Natural lag() const;
    const QuantLib::Calendar& calendar() const;
    bool delaysIfIntervening() const;

private:
    QuantLib::Currency currency_;
    QuantLib::Natural lag_;
    QuantLib::Calendar calendar_;
    bool delaysIfIntervening_;
};

class FxSettlementConvention {
public:
    //! Enum allowing for non-standard date generation rules.
    enum class DateRule {
        Standard
    };

    FxSettlementConvention(QuantLib::Calendar settlementCalendar, std::vector<FxCurrencySettlementRule> rules,
        DateRule dateRule = DateRule::Standard);

    const QuantLib::Calendar& settlementCalendar() const;
    const std::vector<FxCurrencySettlementRule>& rules() const;
    DateRule dateRule() const;
    // Gives maximum lag over all rules. Should not be used directly for spot date generation but can be used in some 
    // circumstances to bypass spot generation if it returns 0. This is rare though. Also used in places for backwards
    // compatibility with legacy code that used a single lag for the FX pair.
    QuantLib::Natural maxLag() const;

private:
    QuantLib::Calendar settlementCalendar_;
    std::vector<FxCurrencySettlementRule> rules_;
    DateRule dateRule_;
    QuantLib::Natural maxLag_;
};

FxSettlementConvention::DateRule parseFxDateGenerationRule(const std::string& s);
std::ostream& operator<<(std::ostream& out, FxSettlementConvention::DateRule dateRule);

//! Simple struct to hold start and end date in the `ShortFxSwapDates` below.
struct FxDateStartEnd {
    QuantLib::Date startDate;
    QuantLib::Date endDate;
    bool operator==(const FxDateStartEnd&) const = default;
};

/*!
 * Struct to hold dates for ON, TN, SN FX swaps and spot date.
 * 
 * `onDates` is optional as it may not always be possible to generate an ON FX swap date schedule.
 * When today is not a valid settlement date for the FX pair, an ON FX swap date schedule cannot be generated.
 * 
 * `tnDates` and `snDates` may be equal to each other. For example, when spot for the FX pair is 1 business day, they 
 * will align. Also, when spot for the FX pair is 2 business days, on certain trade dates around holidays, they may
 * align as well. It is up to consuming code to decide which dates to use.
 */
struct ShortFxSwapDates {
    QuantLib::Date spotDate;
    QuantLib::Date tomDate;
    QuantLib::ext::optional<FxDateStartEnd> onDates;
    FxDateStartEnd tnDates;
    FxDateStartEnd snDates;
};

/*!
 * Generate short FX swap date periods using a currency pair's `FxSettlementConvention`.
 * 
 * The logic in this function follows the general rules outlined in the document:
 * https://www.cmegroup.com/content/dam/cmegroup/documents/ebs_value-date-calendar.pdf
 *
 * If `date` is not supplied, it defaults to the current evaluation date.
 */
ShortFxSwapDates generateShortFxDates(const FxSettlementConvention& fxSettlementConvention,
    const QuantLib::ext::optional<QuantLib::Date>& date = QuantLib::ext::nullopt);

/*!
 * Get spot date using a currency pair's `FxSettlementConvention`.
 *
 * The logic in this function follows the general rules outlined in the document:
 * https://www.cmegroup.com/content/dam/cmegroup/documents/ebs_value-date-calendar.pdf
 *
 * If `date` is not supplied, it defaults to the current evaluation date.
 */
QuantLib::Date spotDate(const FxSettlementConvention& fxSettlementConvention,
    const QuantLib::ext::optional<QuantLib::Date>& date = QuantLib::ext::nullopt);

/*!
 * Generate short FX swap date periods using a calendar for the currency pair and a number of spot days.
 * 
 * \deprecated Use `generateShortFxDates(const FxSettlementConvention&, ...)` instead. This function cannot generate 
 * accurate dates for the FX pair around dates that are holidays for one of the pair's currencies or for USD.
 *
 * If `date` is not supplied, it defaults to the current evaluation date.
 */
[[deprecated("Use generateShortFxDates(const FxSettlementConvention&, ...) instead")]]
ShortFxSwapDates generateShortFxDatesLegacy(const QuantLib::Calendar& cal, QuantLib::Natural spotDays,
    const QuantLib::ext::optional<QuantLib::Date>& date = QuantLib::ext::nullopt);

/*!
 * Generate spot date using a calendar for the currency pair and a number of spot days.
 *
 * \deprecated Use `spotDate(const FxSettlementConvention&, ...)` instead. This function cannot generate
 * an accurate spot date for the FX pair around dates that are holidays for one of the pair's currencies or for USD.
 *
 * If `date` is not supplied, it defaults to the current evaluation date.
 */
[[deprecated("Use spotDate(const FxSettlementConvention&, ...) instead")]]
QuantLib::Date spotDateLegacy(const QuantLib::Calendar& cal, QuantLib::Natural spotDays,
    const QuantLib::ext::optional<QuantLib::Date>& date = QuantLib::ext::nullopt);

} // namespace QuantExt
