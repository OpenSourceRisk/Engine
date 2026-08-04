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
#include <qle/time/fxdategeneration.hpp>
#include <ql/settings.hpp>
#include <ql/time/calendars/weekendsonly.hpp>

namespace QuantExt {

using namespace QuantLib;
using std::string;
using std::vector;

// FxCurrencySettlementRule
FxCurrencySettlementRule::FxCurrencySettlementRule(Currency ccy, Natural lag, Calendar cal, bool delaysIfIntervening)
    : currency_(std::move(ccy)), lag_(lag), calendar_(std::move(cal)), delaysIfIntervening_(delaysIfIntervening) {}

const Currency& FxCurrencySettlementRule::currency() const { return currency_; }

Natural FxCurrencySettlementRule::lag() const { return lag_; }

const Calendar& FxCurrencySettlementRule::calendar() const { return calendar_; }

bool FxCurrencySettlementRule::delaysIfIntervening() const { return delaysIfIntervening_; }

// FxSettlementConvention
FxSettlementConvention::FxSettlementConvention(Calendar settlementCalendar, vector<FxCurrencySettlementRule> rules,
    DateRule dateRule)
    : settlementCalendar_(std::move(settlementCalendar)), rules_(std::move(rules)), dateRule_(dateRule), maxLag_(0) {
    QL_REQUIRE(rules_.size() < 3, "FxSettlementConvention: expected 0, 1 or 2 rules.");
    for (const auto& rule : rules_) {
        maxLag_ = std::max(maxLag_, rule.lag());
    }
}

const Calendar& FxSettlementConvention::settlementCalendar() const { return settlementCalendar_; }

const std::vector<FxCurrencySettlementRule>& FxSettlementConvention::rules() const { return rules_; }

FxSettlementConvention::DateRule FxSettlementConvention::dateRule() const { return dateRule_; }

QuantLib::Natural FxSettlementConvention::maxLag() const { return maxLag_; }

FxSettlementConvention::DateRule parseFxDateGenerationRule(const string& s) {
    if (s == "Standard") {
        return FxSettlementConvention::DateRule::Standard;
    } else {
        QL_FAIL("FxSettlementConvention::DateRule \"" << s << "\" not recognized");
    }
}

std::ostream& operator<<(std::ostream& out, FxSettlementConvention::DateRule dateRule) {
    switch (dateRule) {
    case FxSettlementConvention::DateRule::Standard:
        return out << "Standard";
    default:
        return out << "Unknown FxSettlementConvention::DateRule type (" << static_cast<int>(dateRule) << ")";
    }
}

// Date generation functions
ShortFxSwapDates generateShortFxDates(const FxSettlementConvention& fxSettlementConvention,
    const ext::optional<Date>& date) {

    // If date is empty, use evaluation date as reference date.
    Date d = date.value_or(Settings::instance().evaluationDate());

    // For brevity in the logic below.
    const auto& settleCal = fxSettlementConvention.settlementCalendar();

    // Result to be populated.
    ShortFxSwapDates result;

    // We should always be able to calculate the TOM date. It is the next available FX pair settlement date.
    result.tomDate = settleCal.advance(d, 1, Days);
    result.tnDates = { result.tomDate, settleCal.advance(result.tomDate, 1, Days) };

    // An ON date schedule is only possible if the reference date is a valid settlement date for the FX pair.
    if (settleCal.isBusinessDay(d)) {
        result.onDates.emplace(d, result.tomDate);
    }

    // Finally, populate the SN dates.
    result.spotDate = spotDate(fxSettlementConvention, d);
    result.snDates = { result.spotDate, settleCal.advance(result.spotDate, 1, Days) };

    return result;
}

Date spotDate(const FxSettlementConvention& fxSettlementConvention, const ext::optional<Date>& date) {

    // If date is empty, use evaluation date as reference date.
    Date d = date.value_or(Settings::instance().evaluationDate());

    // Result to be updated below. In general, there should be rules but we allow for a degenerate 
    // `FxSettlementConvention` with no rules => spotDate is just d adjusted.
    Date spotDate = d;

    // Calculate the spot date. Logic here is based on the logic in the document:
    // https://www.cmegroup.com/content/dam/cmegroup/documents/ebs_value-date-calendar.pdf
    WeekendsOnly woCal;
    for (const auto& rule : fxSettlementConvention.rules()) {
        const Calendar& ruleCal = rule.calendar();
        Natural ruleLag = rule.lag();

        // For some currencies, e.g. ILS, a holiday between trade and value date does not postpone the value date. We 
        // use the WeekendsOnly calendar to advance the date by the settlement lag in those cases.
        // Otherwise, a holiday between trade and value date does postpone the value date and we use the relevant 
        // calendar to advance the date by the settlement lag.
        Date tmp;
        if (rule.delaysIfIntervening())
            tmp = ruleCal.advance(d, ruleLag, Days);
        else
            tmp = ruleCal.adjust(woCal.advance(d, ruleLag, Days));

        spotDate = std::max(spotDate, tmp);
    }

    // Spot date may still need adjustment according to the settlement calendar.
    spotDate = fxSettlementConvention.settlementCalendar().adjust(spotDate);

    return spotDate;
}

ShortFxSwapDates generateShortFxDatesLegacy(const Calendar& cal, Natural spotDays,
    const ext::optional<Date>& date) {

    // If date is empty, use evaluation date as reference date.
    Date d = date.value_or(Settings::instance().evaluationDate());

    // This is legacy logic and is incorrect around holidays.
    // Should use `generateShortFxDates(const FxSettlementConvention& ...)` instead.
    ShortFxSwapDates result;
    d = cal.adjust(d);
    result.tomDate = cal.advance(d, 1, Days);
    result.onDates.emplace(d, result.tomDate);
    result.tnDates = { result.tomDate, cal.advance(result.tomDate, 1, Days) };
    result.spotDate = cal.advance(d, spotDays, Days);
    result.snDates = { result.spotDate, cal.advance(result.spotDate, 1, Days) };

    return result;
}

Date spotDateLegacy(const Calendar& cal, Natural spotDays, const ext::optional<Date>& date) {
    // If date is empty, use evaluation date as reference date.
    Date d = date.value_or(Settings::instance().evaluationDate());

    // This is legacy logic and is incorrect around holidays.
    // Should use `spotDate(const FxSettlementConvention& ...)` instead.
    return cal.advance(cal.adjust(d), spotDays, Days);
}

} // namespace QuantExt
