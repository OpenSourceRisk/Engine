/*
 Copyright (C) 2026 AcadiaSoft, Inc.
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

/*! \file portfolio/builders/payment.hpp
    \brief Engine builder for Payment
    \ingroup builders
*/

#pragma once

#include <ored/portfolio/builders/cachingenginebuilder.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/marketdata.hpp>

#include <qle/pricingengines/paymentdiscountingengine.hpp>

#include <boost/make_shared.hpp>

namespace ore {
namespace data {

//! Engine Builder for Payment
/*! \ingroup builders */
class PaymentEngineBuilder
    : public CachingPricingEngineBuilder<string, const Currency&, const Currency&, const std::string&> {
public:
    PaymentEngineBuilder() : CachingEngineBuilder("DiscountedCashflows", "DiscountingSwapEngine", {"Payment"}) {}

protected:
    string keyImpl(const Currency& payCcy, const Currency& baseCcy, const std::string& discountCurve) override {
        return payCcy.code() + "_" + baseCcy.code() + "_" + discountCurve;
    }

    virtual QuantLib::ext::shared_ptr<PricingEngine> engineImpl(const Currency& payCcy, const Currency& baseCcy,
                                                                const std::string& discountCurve) override {
        auto yts = discountCurve.empty()
                       ? market_->discountCurve(payCcy.code(), configuration(MarketContext::pricing))
                       : indexOrYieldCurve(market_, discountCurve, configuration(MarketContext::pricing));
        Handle<Quote> fx;
        if (payCcy != baseCcy)
            fx = market_->fxRate(payCcy.code() + baseCcy.code(), configuration(MarketContext::pricing));
        auto [p, c] = getSettlementLag();
        return QuantLib::ext::make_shared<QuantExt::PaymentDiscountingEngine>(yts, fx, ext::nullopt, p,
                                                                              std::monostate(), c);
    }
};

} // namespace data
} // namespace ore
