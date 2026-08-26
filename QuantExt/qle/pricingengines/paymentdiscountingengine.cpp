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

#include <ql/cashflows/cashflows.hpp>
#include <qle/pricingengines/paymentdiscountingengine.hpp>

namespace QuantExt {

PaymentDiscountingEngine::PaymentDiscountingEngine(const Handle<YieldTermStructure>& discountCurve,
                                                   const Handle<Quote>& spotFX,
                                                   QuantLib::ext::optional<bool> includeSettlementDateFlows,
                                                   std::variant<std::monostate, Date, Period> settlementDate,
                                                   std::variant<std::monostate, Date, Period> npvDate,
                                                   const Calendar& settlementCalendar)
    : discountCurve_(discountCurve), spotFX_(spotFX), includeSettlementDateFlows_(includeSettlementDateFlows),
      settlementDate_(settlementDate), npvDate_(npvDate), settlementCalendar_(settlementCalendar) {
    registerWith(discountCurve_);
    if (!spotFX.empty())
        registerWith(spotFX);
}

namespace {
template <class... Ts> struct overloaded : Ts... {
    using Ts::operator()...;
};
void setDate(Date& d, const std::variant<std::monostate, Date, Period>& p, const Date& ref, const Calendar& cal,
             const std::string& s) {
    std::visit(
        overloaded{[&d, &ref](const std::monostate&) { d = ref; },
                   [&d, &ref, &s](const Date& p) {
                       d = p == Date() ? ref : p;
                       QL_REQUIRE(d >= ref, s + " (" << d << ") before discount curve reference date (" << ref << ")");
                   },
                   [&d, &ref, &cal, &s](const Period& p) {
                       d = cal.empty() ? ref + p : cal.advance(ref, p);
                       QL_REQUIRE(d >= ref, s + " (" << d << ") before discount curve reference date (" << ref << ")");
                   }},
        p);
}
} // namespace

void PaymentDiscountingEngine::calculate() const {
    QL_REQUIRE(!discountCurve_.empty(), "discounting term structure handle is empty");

    results_.value = 0.0;
    results_.errorEstimate = Null<Real>();

    Date refDate = discountCurve_->referenceDate();
    Date settlementDate;

    setDate(settlementDate, settlementDate_, refDate, settlementCalendar_, "settlement date");
    setDate(results_.valuationDate, npvDate_, refDate, settlementCalendar_, "npv date");

    bool includeRefDateFlows =
        includeSettlementDateFlows_ ? *includeSettlementDateFlows_ : Settings::instance().includeReferenceDateEvents();

    Real NPV = 0.0;
    if (!arguments_.cashflow->hasOccurred(settlementDate, includeRefDateFlows))
        NPV = arguments_.cashflow->amount() * discountCurve_->discount(arguments_.cashflow->date());

    results_.additionalResults["premiumAmount"] = arguments_.cashflow->amount();
    results_.additionalResults["premiumDate"] = arguments_.cashflow->date();
    results_.additionalResults["premiumDiscountFactor"] = discountCurve_->discount(arguments_.cashflow->date());

    if (arguments_.fxIndex) {
        auto fixingDate = arguments_.fixingDate.has_value()
                              ? *arguments_.fixingDate
                              : arguments_.fxIndex->fixingDate(arguments_.cashflow->date());
        auto fxRate = arguments_.fxIndex->fixing(fixingDate);
        NPV *= fxRate;
        results_.additionalResults["premiumFxRateDate"] = fixingDate;
        results_.additionalResults["premiumFxRate"] = fxRate;
    }

    if (!spotFX_.empty()) {
        NPV *= spotFX_->value();
        results_.additionalResults["premium_fx_spot_rate"] = spotFX_->value();
    }

    results_.value = NPV / discountCurve_->discount(results_.valuationDate);

} // calculate
} // namespace QuantExt
