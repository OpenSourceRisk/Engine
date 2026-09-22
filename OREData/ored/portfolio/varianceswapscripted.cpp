/*
 Copyright (C) 2020 Quaternion Risk Management Ltd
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

#include <ored/portfolio/varianceswapscripted.hpp>
#include <ored/portfolio/underlying.hpp>
#include <ored/scripting/utilities.hpp>

#include <ored/utilities/parsers.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/to_string.hpp>

#include <boost/lexical_cast.hpp>

using namespace std;

namespace ore {
namespace data {

static const string variance_swap_script =
    "NUMBER i, realisedVariance, adjStrike, payoff;\n"
    "NUMBER adjCap, adjFloor;\n"
    "NUMBER price_i, price_i_1;\n"
    "FOR i IN (2, SIZE(ObservationSchedule), 1) DO\n"
    "    price_i = Underlying(ObservationSchedule[i]);\n"
    "    price_i_1 = Underlying(ObservationSchedule[i-1]);\n"
    "    realisedVariance = realisedVariance + pow(ln(price_i/price_i_1), 2);\n"
    "END;\n"
    "realisedVariance = (252 / (SIZE(ObservationSchedule) - 1)) * realisedVariance;\n"
    "adjCap = Strike * Cap;\n"
    "adjFloor = Strike * Floor;\n"
    "IF VariancePayoff == 1 THEN\n"
    "    adjStrike = pow(Strike, 2);\n"
    "    adjCap = pow(adjCap, 2);\n"
    "    adjFloor = pow(adjFloor, 2);\n"
    "ELSE\n"
    "    realisedVariance = sqrt(realisedVariance);\n"
    "    adjStrike = Strike;\n"
    "END;\n"
    "IF Cap != 0 THEN\n"
    "    realisedVariance = min(adjCap, realisedVariance);\n"
    "END;\n"
    "IF Floor != 0 THEN\n"
    "    realisedVariance = max(adjFloor, realisedVariance);\n"
    "END;\n"
    "payoff = Notional * (realisedVariance - adjStrike);\n"
    "payoff = PAY(payoff, SettlementDate, SettlementDate, PayCcy);\n"
    "Swap =  LongShort * payoff;\n";


void VarianceSwapScripted::build(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {
    clear();
    initIndices();

    string ccy = parseCurrency(currency_).code();
    Date start = parseDate(startDate_);
    Date end = parseDate(endDate_);
    Calendar calendar = parseCalendar(calendar_);
    auto positionType = parsePositionType(longShort_);

    if (calendar.empty())
        calendar = parseCalendar(ccy);

    vector<string> observationDates;
    for (Date d = calendar.advance(start, 1 * Days); d <= end; d = calendar.advance(d, 1 * Days))
        observationDates.push_back(to_string(d));
    ScheduleData observationSchedule(ScheduleDates("NullCalendar", "Unadjusted", "", observationDates));
    productTag_ = "SingleAssetOption({AssetClass})";

    // define script variables
    events_.emplace_back("ObservationSchedule", observationSchedule);
    events_.emplace_back("SettlementDate", endDate_);

    numbers_.emplace_back("Number", "Strike", to_string(strike_));
    numbers_.emplace_back("Number", "Notional", to_string(notional_));
    numbers_.emplace_back("Number", "LongShort", positionType == Position::Long ? "1" : "-1");
    numbers_.emplace_back("Number", "VariancePayoff", parseMomentType(momentType_) == MomentType::Variance ? "1" : "-1");
    numbers_.emplace_back("Number", "Cap", to_string(cap_));
    numbers_.emplace_back("Number", "Floor", to_string(floor_));
    
    currencies_.emplace_back("Currency", "PayCcy", currency_);

    // FIXME: handle 'addPastDividends'
    script_ = {{
        "",
        ScriptedTradeScriptData(variance_swap_script, "Swap", {},
            {{"currentNotional", "Notional"}, {"notionalCurrency", "PayCcy"}}, {})
    }};

    ScriptedTrade::build(engineFactory);
}

void VarianceSwapScripted::initIndices() {
    indices_.emplace_back("Index", "Underlying", scriptedIndexName(underlying_));
}

void VarianceSwapScripted::setIsdaTaxonomyFields() {
}

void VarianceSwapScripted::fromXML(XMLNode* node) {
}

XMLNode* VarianceSwapScripted::toXML(XMLDocument& doc) const {
    return nullptr;
}

} // namespace data
} // namespace ore