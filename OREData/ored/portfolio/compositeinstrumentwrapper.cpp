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

#include <ored/portfolio/compositeinstrumentwrapper.hpp>
#include <ql/instrument.hpp>
#include <ql/quote.hpp>
#include <ql/settings.hpp>

namespace ore {
namespace data {

using QuantLib::Settings;

CompositeInstrumentWrapper::CompositeInstrumentWrapper(const std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>>&
                                                           wrappers,
    const std::vector<Handle<Quote>>& fxRates, const Date& valuationDate, const std::vector<std::string>& npvCurrencies,
    const std::vector<std::string>& discountCurves, const std::vector<CashflowModifier>& cashflowModifier)
    : InstrumentWrapper(), wrappers_(wrappers), fxRates_(fxRates), npvCurrencies_(npvCurrencies),
      discountCurves_(discountCurves), cashflowModifier_(cashflowModifier), valuationDate_(valuationDate) {

    QL_REQUIRE(wrappers_.size() > 0, "no instrument wrappers provided");
    QL_REQUIRE(cashflowModifier_.empty() || cashflowModifier_.size() == wrappers_.size(),
        "wrappers (" << wrappers_.size() << ") must match cashflowModifiers (" << cashflowModifier_.size() << ")");
    QL_REQUIRE(fxRates_.empty() || fxRates_.size() == wrappers_.size(), "unexpected number of fxRates provided");
    QL_REQUIRE(npvCurrencies_.empty() || npvCurrencies_.size() == wrappers_.size(),
        "unexpected number of NPV currencies");
    QL_REQUIRE(discountCurves_.empty() || discountCurves_.size() == wrappers_.size(),
        "unexpected number of discount curves");

    for (const auto& w : wrappers_) {
        auto tmp = w->additionalInstruments();
        auto tmp2 = w->additionalMultipliers();
        additionalInstruments_.insert(additionalInstruments_.end(), tmp.begin(), tmp.end());
        additionalMultipliers_.insert(additionalMultipliers_.end(), tmp2.begin(), tmp2.end());
        legInfo_.insert(legInfo_.end(), w->legInfo().begin(), w->legInfo().end());
    }
    componentAdditionalInstruments_ = additionalInstruments_.size();
    componentLegs_ = legInfo_.size();
}

std::vector<TradeCashflowReportData> CompositeInstrumentWrapper::cashflows(
    const std::string& baseCurrency, const QuantLib::ext::shared_ptr<Market>& market,
    const std::string& configuration, bool includePastCashflows, const CashflowWindow* window,
    CashflowDataMode mode, const std::string& npvCurrency, const std::string& discountCurve) const {
    std::vector<TradeCashflowReportData> result;
    Size offset = 0;
    for (Size i = 0; i < wrappers_.size(); ++i) {
        auto flows = wrappers_[i]->cashflows(baseCurrency, market, configuration, includePastCashflows, window, mode,
            npvCurrencies_.empty() ? npvCurrency : npvCurrencies_[i],
            discountCurves_.empty() ? discountCurve : discountCurves_[i]);
        // apply modifier
        if (!cashflowModifier_.empty())
            cashflowModifier_[i](flows, mode);
        // update legNo in result
        Size nextOffset = offset;
        if (mode == CashflowDataMode::Report) {
            for (auto& flow : flows) {
                flow.legNo += offset;
                nextOffset = std::max(nextOffset, flow.legNo + 1);
            }
        }
        offset = nextOffset;
        // insert into results
        result.insert(result.end(), flows.begin(), flows.end());
    }
    // addPremium() adds to additionalInstruments and legInfo, we need to add the cashflows from those
    if (additionalInstruments_.size() > componentAdditionalInstruments_ || legInfo_.size() > componentLegs_) {
        VanillaInstrument ownCashflows(
            nullptr, multiplier() * multiplier2(),
            {additionalInstruments_.begin() + componentAdditionalInstruments_, additionalInstruments_.end()},
            {additionalMultipliers_.begin() + componentAdditionalInstruments_, additionalMultipliers_.end()},
            {legInfo_.begin() + componentLegs_, legInfo_.end()});
        auto flows = ownCashflows.cashflows(baseCurrency, market, configuration, includePastCashflows, window, mode,
                                            npvCurrency, discountCurve);
        if (mode == CashflowDataMode::Report) {
            for (auto& flow : flows)
                flow.legNo += offset;
        }
        result.insert(result.end(), flows.begin(), flows.end());
    }
    return result;
}

void CompositeInstrumentWrapper::initialise(const std::vector<QuantLib::Date>& dates) {
    for (auto& w : wrappers_)
        w->initialise(dates);
};

void CompositeInstrumentWrapper::reset() {
    for (auto& w : wrappers_) {
        w->reset();
    }
}

QuantLib::Real CompositeInstrumentWrapper::NPV() const {
    Date today = Settings::instance().evaluationDate();
    if (valuationDate_ != Date()) {
        QL_REQUIRE(today == valuationDate_, "today must be the expected valuation date for this trade");
    }
    Real npv = 0;
    for (Size i = 0; i < wrappers_.size(); i++) {
        npv += wrappers_[i]->NPV() * (fxRates_.empty() ? 1.0 : fxRates_[i]->value());
    }
    for (Size i = componentAdditionalInstruments_; i < additionalInstruments_.size(); ++i)
        npv += getTimedNPV(additionalInstruments_[i]) * additionalMultipliers_[i];
    for (auto& w : wrappers_) {
        numberOfPricings_ += w->getNumberOfPricings();
        cumulativePricingTime_ += w->getCumulativePricingTime();
        w->resetPricingStats();
    }
    return npv;
}

const std::map<std::string, QuantLib::ext::any>& CompositeInstrumentWrapper::additionalResults() const {
    additionalResults_.clear();
    for (Size i = 0; i < wrappers_.size(); ++i) {
        std::string postFix = "_" + std::to_string(i);
        const auto& cmpResults = wrappers_[i]->additionalResults();
        for (auto const& r : cmpResults) {
            additionalResults_[r.first + postFix] = r.second;
        }
        additionalResults_["__multiplier" + postFix] =
            wrappers_[i]->multiplier() * wrappers_[i]->multiplier2();
        additionalResults_["__fx_conversion" + postFix] = fxRates_.empty() ? 1.0 : fxRates_[i]->value();
        additionalResults_["__npv" + postFix] = wrappers_[i]->NPV();
    }
    return additionalResults_;
}

void CompositeInstrumentWrapper::updateQlInstruments() {
    for (auto& w : wrappers_) {
        w->updateQlInstruments();
    }
    for (Size i = componentAdditionalInstruments_; i < additionalInstruments_.size(); ++i)
        additionalInstruments_[i]->deepUpdate();
}

bool CompositeInstrumentWrapper::isOption() {
    for (const auto& w : wrappers_) {
        if (w->isOption()) {
            return true;
        }
    }
    return false;
}

CompositeInstrumentWrapper::CashflowModifier CompositeInstrumentWrapper::identityCashflowModifier() {
    return [](std::vector<TradeCashflowReportData>& d, CashflowDataMode) { return; };
}

} // namespace data
} // namespace ore
