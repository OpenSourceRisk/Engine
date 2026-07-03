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

#include <ored/portfolio/builders/fxdoubletouchoption.hpp>
#include <ored/portfolio/fxdoubletouchoption.hpp>
#include <ored/portfolio/genericbarrieroption.hpp>
#include <ored/portfolio/underlying.hpp>
#include <ored/utilities/parsers.hpp>

namespace ore {
namespace data {

namespace {

QuantLib::Date calculateOptionPaymentDate(const QuantLib::Date& expiryDate,
                                          const QuantLib::ext::optional<OptionPaymentData>& opd) {
    QuantLib::Date paymentDate = expiryDate;
    if (opd) {
        if (opd->rulesBased()) {
            const QuantLib::Calendar& cal = opd->calendar();
            QL_REQUIRE(cal != QuantLib::Calendar(), "Need a non-empty calendar for rules based payment date.");
            paymentDate = cal.advance(expiryDate, opd->lag(), QuantLib::Days, opd->convention());
        } else {
            const std::vector<QuantLib::Date>& dates = opd->dates();
            QL_REQUIRE(!dates.empty(), "Need at least one payment date.");
            paymentDate = dates.front();
        }
        QL_REQUIRE(paymentDate >= expiryDate, "Payment date must be greater than or equal to expiry date.");
    }
    return paymentDate;
}

} // namespace

QuantLib::ext::shared_ptr<ore::data::Trade>
FxDoubleTouchOptionScriptedEngineBuilder::build(const Trade* trade,
                                                const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {

    auto fxDoubleTouchOption = dynamic_cast<const ore::data::FxDoubleTouchOption*>(trade);
    QL_REQUIRE(fxDoubleTouchOption != nullptr,
               "FxDoubleTouchOptionScriptedEngineBuilder: internal error, could not cast to "
               "ore::data::FxDoubleTouchOption. Contact dev.");

    const auto& originalOptionData = fxDoubleTouchOption->option();
    QL_REQUIRE(originalOptionData.exerciseDates().size() == 1, "Expected exactly one exercise date");

    const auto& originalBarrierData = fxDoubleTouchOption->barrier();
    QL_REQUIRE(originalBarrierData.levels().size() == 2, "Expected exactly two barrier levels");
    QL_REQUIRE(originalBarrierData.rebate() == 0.0, "Rebates are not supported for FxDoubleTouchOption");

    QuantLib::Real levelLow = originalBarrierData.levels()[0].value();
    QuantLib::Real levelHigh = originalBarrierData.levels()[1].value();
    QL_REQUIRE(levelLow < levelHigh, "barrier levels are not in ascending order");

    std::string foreignCurrency = fxDoubleTouchOption->foreignCurrency();
    std::string domesticCurrency = fxDoubleTouchOption->domesticCurrency();
    const std::string& payoffCurrency = fxDoubleTouchOption->payoffCurrency();
    if (payoffCurrency == foreignCurrency) {
        levelLow = 1.0 / levelLow;
        levelHigh = 1.0 / levelHigh;
        std::swap(levelLow, levelHigh);
        std::swap(foreignCurrency, domesticCurrency);
    } else if (payoffCurrency != domesticCurrency) {
        QL_FAIL("Invalid Payoff currency (" << payoffCurrency << ") for FxDoubleTouchOption " << foreignCurrency
                                            << domesticCurrency);
    }

    OptionData optionData(
        originalOptionData.longShort(), originalOptionData.callPut(), originalOptionData.style(),
        true, originalOptionData.exerciseDates(), originalOptionData.settlement(), originalOptionData.settlementMethod(),
        originalOptionData.premiumData(), originalOptionData.exerciseFees(), originalOptionData.exercisePrices(),
        originalOptionData.noticePeriod(), originalOptionData.noticeCalendar(), originalOptionData.noticeConvention(),
        originalOptionData.exerciseFeeDates(), originalOptionData.exerciseFeeTypes(),
        originalOptionData.exerciseFeeCurrencies(), originalOptionData.exerciseFeeSettlementPeriod(),
        originalOptionData.exerciseFeeSettlementCalendar(), originalOptionData.exerciseFeeSettlementConvention(),
        "CashOrNothing", originalOptionData.payoffType2(), originalOptionData.automaticExercise(),
        originalOptionData.exerciseData(), originalOptionData.paymentData(), originalOptionData.midCouponExercise(),
        originalOptionData.cashSettlementCurrency(), originalOptionData.cashSettlementFxIndex(),
        originalOptionData.cashSettlementFixingDate());

    QuantLib::Date expiryDate = parseDate(originalOptionData.exerciseDates().front());
    QuantLib::Date settlementDate = calculateOptionPaymentDate(expiryDate, originalOptionData.paymentData());
    QuantLib::Date startDate = parseDate(fxDoubleTouchOption->startDate());

    std::string indexName = fxDoubleTouchOption->fxIndex().empty()
                                ? "GENERIC-" + foreignCurrency + "-" + domesticCurrency
                                : fxDoubleTouchOption->fxIndex().substr(3);
    auto underlying = QuantLib::ext::make_shared<FXUnderlying>("FX", indexName, 1.0);
    ScheduleData monitoringDates(ScheduleRules(to_string(startDate), to_string(expiryDate), "1D",
                                               fxDoubleTouchOption->calendar(), "Following", "Unadjusted", "Backward"));

    const bool isKnockIn = parseDoubleBarrierType(originalBarrierData.type()) == QuantLib::DoubleBarrier::KnockIn;
    const std::string lowerType = isKnockIn ? "DownAndIn" : "DownAndOut";
    const std::string upperType = isKnockIn ? "UpAndIn" : "UpAndOut";
    auto lowerBarrier =
        BarrierData(lowerType, {levelLow}, 0.0, {TradeBarrier(levelLow, "")}, originalBarrierData.style(),
                    originalBarrierData.strictComparison(), originalBarrierData.overrideTriggered());
    auto upperBarrier =
        BarrierData(upperType, {levelHigh}, 0.0, {TradeBarrier(levelHigh, "")}, originalBarrierData.style(),
                    originalBarrierData.strictComparison(), originalBarrierData.overrideTriggered());

    auto scriptedTrade = QuantLib::ext::make_shared<GenericBarrierOption>(
        std::vector<QuantLib::ext::shared_ptr<Underlying>>{underlying}, optionData, std::vector<BarrierData>{lowerBarrier, upperBarrier},
        monitoringDates, std::vector<BarrierData>{}, payoffCurrency, to_string(settlementDate), "", "",
        to_string(fxDoubleTouchOption->payoffAmount()), "KoAlways");
    scriptedTrade->build(engineFactory);
    return scriptedTrade;
}

} // namespace data
} // namespace oreplus
