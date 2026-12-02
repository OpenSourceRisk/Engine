/*
  Copyright (C) 2017 Quaternion Risk Management Ltd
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

#include <ored/portfolio/builders/fxdigitalbarrieroption.hpp>
#include <ored/portfolio/fxdigitalbarrieroption.hpp>
#include <ored/portfolio/genericbarrieroption.hpp>
#include <ored/portfolio/underlying.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/instrumentparsers.hpp>
#include <ored/utilities/to_string.hpp>
#include <ql/errors.hpp>
#include <ql/settings.hpp>

namespace ore {
namespace data {

QuantLib::ext::shared_ptr<ore::data::Trade>
FxDigitalBarrierOptionScriptedEngineBuilder::build(const Trade* trade,
                                                   const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {

    auto fxDigitalBarrierOption = dynamic_cast<const ore::data::FxDigitalBarrierOption*>(trade);
    QL_REQUIRE(fxDigitalBarrierOption != nullptr,
               "FxDigitalBarrierOptionScriptedEngineBuilder: internal error, could not cast to "
               "ore::data::FxDigitalBarrierOption. Contact dev.");

    const auto& originalOptionData = fxDigitalBarrierOption->option();
    QL_REQUIRE(originalOptionData.exerciseDates().size() == 1, "Expected exactly one exercise date");
    QL_REQUIRE(originalOptionData.style() == "European", "Option Style unknown: " << originalOptionData.style());

    const auto& originalBarrierData = fxDigitalBarrierOption->barrier();
    QL_REQUIRE(originalBarrierData.levels().size() == 1, "Expected exactly one barrier level");
    QL_REQUIRE(originalBarrierData.style().empty() || originalBarrierData.style() == "American",
               "Only american barrier style supported");

    QuantLib::Real strike = fxDigitalBarrierOption->strike();
    QuantLib::Real level = originalBarrierData.levels().front().value();
    QL_REQUIRE(strike > 0.0 && !QuantLib::close_enough(strike, 0.0), "Invalid strike " << strike);
    QL_REQUIRE(level > 0.0 && !QuantLib::close_enough(level, 0.0), "Invalid barrier level " << level);
    std::string foreignCurrency = fxDigitalBarrierOption->foreignCurrency();
    std::string domesticCurrency = fxDigitalBarrierOption->domesticCurrency();
    std::string barrierType = originalBarrierData.type();
    Option::Type optionType = parseOptionType(originalOptionData.callPut());
    const std::string& payoffCurrency = fxDigitalBarrierOption->payoffCurrency();
    if (!payoffCurrency.empty() && payoffCurrency != domesticCurrency && payoffCurrency != foreignCurrency) {
        QL_FAIL("Invalid Payoff currency (" << payoffCurrency << ") for FxDigitalBarrierOption " << foreignCurrency
                                            << domesticCurrency);
    }

    if (payoffCurrency == foreignCurrency) {
        strike = 1.0 / strike;
        level = 1.0 / level;
        std::swap(foreignCurrency, domesticCurrency);
        optionType = optionType == QuantLib::Option::Call ? QuantLib::Option::Put : QuantLib::Option::Call;
        if (barrierType == "DownAndIn")
            barrierType = "UpAndIn";
        else if (barrierType == "UpAndIn")
            barrierType = "DownAndIn";
        else if (barrierType == "DownAndOut")
            barrierType = "UpAndOut";
        else if (barrierType == "UpAndOut")
            barrierType = "DownAndOut";
    }

    OptionData optionData(
        originalOptionData.longShort(), optionType == QuantLib::Option::Call ? "Call" : "Put",
        originalOptionData.style(), true, originalOptionData.exerciseDates(), originalOptionData.settlement(),
        originalOptionData.settlementMethod(), originalOptionData.premiumData(), originalOptionData.exerciseFees(),
        originalOptionData.exercisePrices(), originalOptionData.noticePeriod(), originalOptionData.noticeCalendar(),
        originalOptionData.noticeConvention(), originalOptionData.exerciseFeeDates(),
        originalOptionData.exerciseFeeTypes(), originalOptionData.exerciseFeeCurrencies(),
        originalOptionData.exerciseFeeSettlementPeriod(), originalOptionData.exerciseFeeSettlementCalendar(),
        originalOptionData.exerciseFeeSettlementConvention(), "CashOrNothing", originalOptionData.payoffType2(),
        originalOptionData.automaticExercise(), originalOptionData.exerciseData(), originalOptionData.paymentData(),
        originalOptionData.midCouponExercise(), originalOptionData.cashSettlementCurrency(),
        originalOptionData.cashSettlementFxIndex(), originalOptionData.cashSettlementFixingDate());

    QuantLib::Date expiryDate = parseDate(originalOptionData.exerciseDates().front());
    QuantLib::Date startDate = fxDigitalBarrierOption->startDate().empty() ? Settings::instance().evaluationDate()
                                                                            : parseDate(fxDigitalBarrierOption->startDate());

    const bool isOutBarrier = barrierType == "DownAndOut" || barrierType == "UpAndOut";
    const std::string rebatePayTime = isOutBarrier ? "atHit" : "atExpiry";
    auto barrierData =
        BarrierData(barrierType, {level}, originalBarrierData.rebate(), {TradeBarrier(level, "")}, domesticCurrency,
                    rebatePayTime, originalBarrierData.style(), originalBarrierData.strictComparison(),
                    originalBarrierData.overrideTriggered());
    const std::string terminalType = optionType == QuantLib::Option::Call ? "UpAndIn" : "DownAndIn";
    // Use strict comparison "1" so the terminal condition includes equality at strike.
    auto terminalDigitalCondition =
        BarrierData(terminalType, {strike}, 0.0, {TradeBarrier(strike, "")}, "", std::optional<std::string>("1"));

    // Use the trade-specified fixing index when supplied.
    std::string indexName = fxDigitalBarrierOption->fxIndex().empty()
                                ? "GENERIC-" + foreignCurrency + "-" + domesticCurrency
                                : fxDigitalBarrierOption->fxIndex().substr(3);
    auto underlying = QuantLib::ext::make_shared<FXUnderlying>("FX", indexName, 1.0);
    ScheduleData monitoringDates(ScheduleRules(to_string(startDate), to_string(expiryDate), "1D",
                                               fxDigitalBarrierOption->calendar(), "Following", "Unadjusted", "Backward"));

    auto scriptedTrade = QuantLib::ext::make_shared<GenericBarrierOption>(
        std::vector<QuantLib::ext::shared_ptr<Underlying>>{underlying}, optionData, std::vector<BarrierData>{barrierData},
        monitoringDates, std::vector<BarrierData>{terminalDigitalCondition}, domesticCurrency, to_string(expiryDate), "", "",
        to_string(fxDigitalBarrierOption->payoffAmount()), "KoAlways");
    scriptedTrade->build(engineFactory);
    return scriptedTrade;
}

} // namespace data
} // namespace ore
