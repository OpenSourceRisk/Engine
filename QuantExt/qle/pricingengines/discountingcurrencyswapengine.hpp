/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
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

/*! \file qle/pricingengines/discountingcurrencyswapengine.hpp
    \brief discounting currency swap engine

        \ingroup engines
*/

#ifndef quantext_discounting_currencyswap_engine_hpp
#define quantext_discounting_currencyswap_engine_hpp

#include <ql/currency.hpp>
#include <ql/handle.hpp>
#include <ql/termstructures/yieldtermstructure.hpp>

#include <qle/instruments/currencyswap.hpp>

namespace QuantExt {

//! %Discounting %CurrencySwap Engine

/*! This class generalizes QuantLib's DiscountingSwapEngine. It takes
    leg currencies into account and converts into the provided "npv
    currency", which must be one of the leg currencies. The evaluation
    date is the reference date of either of the discounting curves (which
    must be equal).

            \ingroup engines
*/
class DiscountingCurrencySwapEngine : public CurrencySwap::engine {
public:
    /*! The FX spots must be given as units of npvCurrency per respective
      currency. The spots must be given w.r.t. a settlement date equal
      to the npv date. */
    DiscountingCurrencySwapEngine(const std::vector<Handle<YieldTermStructure>>& discountCurves,
                                  const std::vector<Handle<Quote>>& fxQuotes, const std::vector<Currency>& currencies,
                                  const Currency& npvCurrency,
                                  QuantLib::ext::optional<bool> includeSettlementDateFlows = QuantLib::ext::nullopt,
                                  std::variant<std::monostate, Date, Period> settlementDate = {},
                                  std::variant<std::monostate, Date, Period> npvDate = {},
                                  const Calendar& settlementCalendar = {},
                                  const std::vector<Date>& spotFXSettleDateVec = std::vector<Date>());
    void calculate() const override;
    std::vector<Handle<YieldTermStructure> > discountCurves() { return discountCurves_; }
    std::vector<Currency> currencies() { return currencies_; }
    Currency npvCurrency() { return npvCurrency_; }

private:
    Handle<YieldTermStructure> fetchTS(Currency ccy) const;
    Handle<Quote> fetchFX(Currency ccy) const;

    std::vector<Handle<YieldTermStructure> > discountCurves_;
    std::vector<Handle<Quote> > fxQuotes_;
    std::vector<Currency> currencies_;
    Currency npvCurrency_;
    QuantLib::ext::optional<bool> includeSettlementDateFlows_;
    std::variant<std::monostate, Date, Period> settlementDate_, npvDate_;
    Calendar settlementCalendar_;
    std::vector<Date> spotFXSettleDateVec_;
};
} // namespace QuantExt

#endif
