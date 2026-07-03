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

#include <ored/portfolio/builders/fxdigitaloption.hpp>
#include <ored/portfolio/doubledigitaloption.hpp>
#include <ored/portfolio/fxdigitaloption.hpp>
#include <ored/portfolio/underlying.hpp>
#include <ored/utilities/parsers.hpp>

namespace ore {
namespace data {

namespace {

QuantLib::Date calculateOptionPaymentDate(const std::string&, const std::string&, const QuantLib::Date& expiryDate,
                                          const QuantLib::ext::optional<OptionPaymentData>& opd) {
    QuantLib::Date paymentDate = expiryDate;
    if (opd) {
        if (opd->rulesBased()) {
            const QuantLib::Calendar& cal = opd->calendar();
            QL_REQUIRE(cal != QuantLib::Calendar(), "Need a non-empty calendar for rules based payment date.");
            paymentDate = cal.advance(expiryDate, opd->lag(), QuantLib::Days, opd->convention());
        } else {
            const std::vector<QuantLib::Date>& dates = opd->dates();
            QL_REQUIRE(dates.size() == 1, "Need exactly one payment date for cash settled European option.");
            paymentDate = dates[0];
        }
        QL_REQUIRE(paymentDate >= expiryDate, "Payment date must be greater than or equal to expiry date.");
    }
    return paymentDate;
}

} // namespace

QuantLib::ext::shared_ptr<ore::data::Trade>
FxDigitalOptionScriptedEngineBuilder::build(const Trade* trade,
                                            const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {

    auto fxDigitalOption = dynamic_cast<const ore::data::FxDigitalOption*>(trade);
    QL_REQUIRE(fxDigitalOption != nullptr,
               "FxDigitalOptionScriptedEngineBuilder: internal error, could not cast to ore::data::FxDigitalOption. "
               "Contact dev.");

    const auto& optionData = fxDigitalOption->option();
    QL_REQUIRE(optionData.exerciseDates().size() == 1, "Expected exactly one exercise date");
    QL_REQUIRE(optionData.style() == "European", "Option Style unknown: " << optionData.style());

    QuantLib::Real strike = fxDigitalOption->strike();
    std::string foreignCurrency = fxDigitalOption->foreignCurrency();
    std::string domesticCurrency = fxDigitalOption->domesticCurrency();
    QuantLib::Option::Type optionType = parseOptionType(optionData.callPut());

    const std::string& payoffCurrency = fxDigitalOption->payoffCurrency();
    if (payoffCurrency == foreignCurrency) {
        strike = 1.0 / strike;
        std::swap(foreignCurrency, domesticCurrency);
        optionType = optionType == QuantLib::Option::Call ? QuantLib::Option::Put : QuantLib::Option::Call;
    } else if (!payoffCurrency.empty() && payoffCurrency != domesticCurrency) {
        QL_FAIL("Invalid Payoff currency (" << payoffCurrency << ") for FxDigitalOption " << foreignCurrency
                                            << domesticCurrency);
    }

    std::string indexName = "GENERIC-" + foreignCurrency + "-" + domesticCurrency;
    QuantLib::ext::shared_ptr<Underlying> underlying = QuantLib::ext::make_shared<FXUnderlying>("FX", indexName, 1.0);

    const std::string exerciseDate = optionData.exerciseDates().front();
    QuantLib::Date expiryDate = parseDate(exerciseDate);
    QuantLib::Date paymentDate =
        calculateOptionPaymentDate(fxDigitalOption->id(), fxDigitalOption->tradeType(), expiryDate, optionData.paymentData());

    auto scriptedTrade = QuantLib::ext::make_shared<DoubleDigitalOption>(
        fxDigitalOption->envelope(), exerciseDate, to_string(paymentDate), to_string(fxDigitalOption->payoffAmount()),
        to_string(strike), to_string(-QL_MAX_REAL), optionType == QuantLib::Option::Call ? "Call" : "Put", "Collar",
        optionData.longShort(), underlying, underlying, nullptr, nullptr, domesticCurrency, nullptr, "",
        to_string(QL_MAX_REAL));

    scriptedTrade->build(engineFactory);
    return scriptedTrade;
}

} // namespace data
} // namespace ore
