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

/*! \file ored/portfolio/builders/fxtouchoption.hpp
    \brief
    \ingroup portfolio
*/

#include <ored/portfolio/builders/fxtouchoption.hpp>
#include <ored/portfolio/fxtouchoption.hpp>
#include <ored/portfolio/genericbarrieroption.hpp>
#include <ored/portfolio/underlying.hpp>
#include <ored/utilities/parsers.hpp>
#include <ql/settings.hpp>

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
FxTouchOptionScriptedEngineBuilder::build(const Trade* trade,
                                          const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {

    auto fxTouchOption = dynamic_cast<const ore::data::FxTouchOption*>(trade);
    QL_REQUIRE(fxTouchOption != nullptr,
               "FxTouchOptionScriptedEngineBuilder: internal error, could not cast to ore::data::FxTouchOption. "
               "Contact dev.");

    const auto& originalOptionData = fxTouchOption->option();
    QL_REQUIRE(originalOptionData.exerciseDates().size() == 1, "Expected exactly one exercise date");

    const auto& originalBarrierData = fxTouchOption->barrier();
    QL_REQUIRE(originalBarrierData.levels().size() == 1, "Expected exactly one barrier level");

    QuantLib::Real level = originalBarrierData.levels().front().value();
    std::string foreignCurrency = fxTouchOption->foreignCurrency();
    std::string domesticCurrency = fxTouchOption->domesticCurrency();
    std::string barrierType = originalBarrierData.type();
    const std::string& payoffCurrency = fxTouchOption->payoffCurrency();
    if (!payoffCurrency.empty() && payoffCurrency != domesticCurrency && payoffCurrency != foreignCurrency) {
        QL_FAIL("Invalid Payoff currency (" << payoffCurrency << ") for FxTouchOption " << foreignCurrency
                                            << domesticCurrency);
    }

    OptionData optionData(originalOptionData.longShort(), originalOptionData.callPut(), originalOptionData.style(),
                          originalOptionData.payoffAtExpiry(), originalOptionData.exerciseDates(),
                          originalOptionData.settlement(), originalOptionData.settlementMethod(),
                          originalOptionData.premiumData(), originalOptionData.exerciseFees(),
                          originalOptionData.exercisePrices(), originalOptionData.noticePeriod(),
                          originalOptionData.noticeCalendar(), originalOptionData.noticeConvention(),
                          originalOptionData.exerciseFeeDates(), originalOptionData.exerciseFeeTypes(),
                          originalOptionData.exerciseFeeCurrencies(), originalOptionData.exerciseFeeSettlementPeriod(),
                          originalOptionData.exerciseFeeSettlementCalendar(),
                          originalOptionData.exerciseFeeSettlementConvention(), "CashOrNothing",
                          originalOptionData.payoffType2(), originalOptionData.automaticExercise(),
                          originalOptionData.exerciseData(), originalOptionData.paymentData(),
                          originalOptionData.midCouponExercise(), originalOptionData.cashSettlementCurrency(),
                          originalOptionData.cashSettlementFxIndex(), originalOptionData.cashSettlementFixingDate());

    QuantLib::Date expiryDate = parseDate(originalOptionData.exerciseDates().front());
    QuantLib::Date settlementDate = calculateOptionPaymentDate(expiryDate, originalOptionData.paymentData());

    const bool oneTouchPayAtHit = (barrierType == "DownAndIn" || barrierType == "UpAndIn") && !originalOptionData.payoffAtExpiry();
    QL_REQUIRE(!oneTouchPayAtHit,
               "FxTouchOptionScriptedEngineBuilder does not support payoff-at-hit one-touch options. "
               "Use payoff-at-expiry for scripted delegation.");

    auto barrierData = BarrierData(
        barrierType, {level}, 0.0, {TradeBarrier(level, "")}, originalBarrierData.style(), originalBarrierData.strictComparison(),
        originalBarrierData.overrideTriggered());

    Date startDate = fxTouchOption->startDate().empty() ? Settings::instance().evaluationDate() : parseDate(fxTouchOption->startDate());
    std::string indexName = fxTouchOption->fxIndex().empty() ? "GENERIC-" + foreignCurrency + "-" + domesticCurrency
                                                              : fxTouchOption->fxIndex().substr(3);
    auto underlying = QuantLib::ext::make_shared<FXUnderlying>("FX", indexName, 1.0);
    ScheduleData barrierMonitoringDates(ScheduleRules(to_string(startDate), to_string(expiryDate), "1D", fxTouchOption->calendar(),
                                                      "Following", "Unadjusted", "Backward"));

    auto scriptedTrade = QuantLib::ext::make_shared<GenericBarrierOption>(
        std::vector<QuantLib::ext::shared_ptr<Underlying>>{underlying}, optionData, std::vector<BarrierData>{barrierData},
        barrierMonitoringDates, std::vector<BarrierData>{},
        payoffCurrency, to_string(settlementDate), "", "", to_string(fxTouchOption->payoffAmount()), "KoAlways");
    scriptedTrade->build(engineFactory);
    return scriptedTrade;
}

} // namespace data
} // namespace ore
