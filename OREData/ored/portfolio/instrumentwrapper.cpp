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

#include <qle/utilities/osutils.hpp>
#include <ored/portfolio/instrumentwrapper.hpp>
#include <ored/portfolio/builders/payment.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/portfolio/premiumdata.hpp>
#include <ored/utilities/currencyparser.hpp>
#include <ored/utilities/marketdata.hpp>
#include <ored/utilities/to_string.hpp>
#include <ored/utilities/osutils.hpp>

#include <qle/cashflows/fxlinkedcashflow.hpp>
#include <qle/instruments/payment.hpp>
#include <ql/instrument.hpp>

namespace ore {
namespace data {

using namespace QuantLib;
using namespace QuantExt;
using std::string;

InstrumentWrapper::InstrumentWrapper(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst,
    const std::string& npvCurrency, const std::string& discountCurve, const Real multiplier,
    const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments,
    const std::vector<Real>& additionalMultipliers, std::vector<LegInfo> legInfo)
    : instrument_(inst), npvCurrency_(npvCurrency), discountCurve_(discountCurve), multiplier_(multiplier),
      additionalInstruments_(additionalInstruments), additionalMultipliers_(additionalMultipliers),
      legInfo_(std::move(legInfo)) {
    QL_REQUIRE(additionalInstruments_.size() == additionalMultipliers_.size(),
               "vector size mismatch, instruments (" << additionalInstruments_.size() << ") vs multipliers ("
                                                     << additionalMultipliers_.size() << ")");
}

QuantLib::Real InstrumentWrapper::additionalInstrumentsNPV() const {
    Real npv = 0.0;
    for (QuantLib::Size i = 0; i < additionalInstruments_.size(); ++i)
        npv += additionalInstruments_[i]->NPV() * additionalMultipliers_[i];
    return npv;
}

void InstrumentWrapper::updateQlInstruments() {
    // the instrument might contain nested lazy objects which we also want to be updated
    instrument_->deepUpdate();
    for (QuantLib::Size i = 0; i < additionalInstruments_.size(); ++i)
        additionalInstruments_[i]->deepUpdate();
}

bool InstrumentWrapper::isOption() { return false; }

QuantLib::ext::shared_ptr<QuantLib::Instrument> InstrumentWrapper::qlInstrument(const bool calculate) const {
    if (calculate && instrument_ != nullptr) {
        getTimedNPV(instrument_);
    }
    return instrument_;
}

Real InstrumentWrapper::multiplier() const { return multiplier_; }

const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& InstrumentWrapper::additionalInstruments() const {
    return additionalInstruments_;
}

const std::vector<Real>& InstrumentWrapper::additionalMultipliers() const { return additionalMultipliers_; }

unsigned long long InstrumentWrapper::getCumulativePricingTime() const { return cumulativePricingTime_; }

std::size_t InstrumentWrapper::getNumberOfPricings() const { return numberOfPricings_; }

void InstrumentWrapper::resetPricingStats() const {
    numberOfPricings_ = 0;
    cumulativePricingTime_ = 0;
}

Real InstrumentWrapper::getTimedNPV(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& instr) const {
    if (instr == nullptr)
        return 0.0;
    if (instr->isCalculated() || instr->isExpired())
        return instr->NPV();
    auto t0 = QuantExt::os::nanosecondsClock();
    Real tmp = instr->NPV();
    cumulativePricingTime_ += QuantExt::os::nanosecondsClock() - t0;
    ++numberOfPricings_;
    return tmp;
}

Real InstrumentWrapper::getTimedNPV(const QuantLib::ext::shared_ptr<InstrumentWrapper>& instr) const {
    if (instr == nullptr)
        return 0.0;
    // FIXME assumption: the underlying instrument wrapper has npv currency = this wrapper's npv currency
    Real npv = instr->NPV();
    numberOfPricings_ += instr->getNumberOfPricings();
    cumulativePricingTime_ += instr->getCumulativePricingTime();
    instr->resetPricingStats();
    return npv;
}

Date InstrumentWrapper::addPremiums(
    const Real tradeMultiplier, const PremiumData& premiumData, const Real premiumMultiplier,
    const Currency& tradeCurrency, const string& discountCurve,
    const QuantLib::ext::shared_ptr<EngineFactory>& factory, const string& configuration,
    const QuantLib::ext::shared_ptr<EngineBuilder>& originatingBuilder) {
    Date latestPremiumPayDate = Date::minDate();
    if (premiumData.premiumData().empty())
        return latestPremiumPayDate;
    QL_REQUIRE(tradeMultiplier != 0.0, "InstrumentWrapper::addPremiums(): trade multiplier must be non-zero.");

    auto engineFactoryOverride = QuantLib::ext::make_shared<EngineFactory>(*factory);
    if (originatingBuilder) {
        auto isPayment = [](const std::string& s) { return s == "Payment"; };
        auto origSettlementLag = originatingBuilder->getSettlementLag();
        engineFactoryOverride->setEngineParameterOverrides(
            {{*originatingBuilder->tradeTypes().begin(),
              isPayment,
              {{"SettlementLag", ore::data::to_string(origSettlementLag.first)},
               {"SettlementCalendar", origSettlementLag.second.name()}}}});
    }

    for (const auto& d : premiumData.premiumData()) {
        QL_REQUIRE(d.amount != Null<Real>(), "InstrumentWrapper contains invalid premium data.");
        Currency premiumCurrency = CurrencyParser::instance().parseCurrencyWithMinors(d.ccy);
        Real premiumAmount = CurrencyParser::instance().convertMinorToMajorCurrency(d.ccy, d.amount);
        Currency payCurrency = d.payCurrency.empty()
                                   ? premiumCurrency
                                   : CurrencyParser::instance().parseCurrencyWithMinors(d.payCurrency);
        QuantLib::ext::shared_ptr<QuantExt::FxIndex> fxIndex;
        std::optional<Date> fixingDate;
        if (payCurrency != premiumCurrency) {
            QL_REQUIRE(!d.fxIndex.empty(), "Premium currency " << premiumCurrency << " differs from payment currency "
                                                               << payCurrency << ", but no FX index is provided.");
            fxIndex = buildFxIndex(d.fxIndex, payCurrency.code(), premiumCurrency.code(), factory->market(),
                                   configuration, true);
            if (!d.fixingDate.empty())
                fixingDate = parseDate(d.fixingDate);
        }
        auto fee = QuantLib::ext::make_shared<QuantExt::Payment>(premiumAmount, premiumCurrency, d.payDate,
                                                                 payCurrency, fxIndex, fixingDate);
        auto builder = ext::dynamic_pointer_cast<PaymentEngineBuilder>(engineFactoryOverride->builder("Payment"));
        QL_REQUIRE(builder, "Internal error: could not cast builder to PaymentEngineBuilder.");
        fee->setPricingEngine(builder->engine(payCurrency, tradeCurrency, discountCurve));

        // Leg cashflows are scaled by the wrapper multiplier
        Leg premiumLeg;
        if (premiumCurrency != payCurrency) {
            Date fxFixingDate = fixingDate ? *fixingDate : fxIndex->fixingDate(fee->cashFlow()->date());
            premiumLeg.push_back(QuantLib::ext::make_shared<QuantExt::FXLinkedTypedCashFlow>(
                fee->cashFlow()->date(), fxFixingDate, fee->cashFlow()->amount() * premiumMultiplier / tradeMultiplier,
                fxIndex, QuantExt::TypedCashFlow::Type::Premium));
        } else {
            premiumLeg.push_back(QuantLib::ext::make_shared<QuantExt::TypedCashFlow>(
                fee->cashFlow()->amount() * premiumMultiplier / tradeMultiplier, fee->cashFlow()->date(),
                QuantExt::TypedCashFlow::Type::Premium));
        }
        additionalInstruments_.push_back(fee);
        additionalMultipliers_.push_back(premiumMultiplier);
        legInfo_.push_back({std::move(premiumLeg), payCurrency.code(), false, LegCashflowInclusion::Always});
        latestPremiumPayDate = std::max(latestPremiumPayDate, d.payDate);
        DLOG("added fee " << d.amount << " " << d.ccy << " payable on " << d.payDate << " to instrument");
    }
    return latestPremiumPayDate;
}

std::vector<TradeCashflowReportData> InstrumentWrapper::cashflows(const std::string& baseCurrency,
    const QuantLib::ext::shared_ptr<ore::data::Market>& market, const std::string& configuration,
    const bool includePastCashflows, const CashflowWindow* window, const CashflowDataMode mode) const {
    std::vector<TradeCashflowReportData> result;
    const bool includeOptionalData = mode == CashflowDataMode::Report;

    QL_REQUIRE(!includeOptionalData || market, "InstrumentWrapper::cashflows(): market is required for optional report data.");

    Date asof = Settings::instance().evaluationDate();

    Handle<YieldTermStructure> specificDiscountCurve;
    if (includeOptionalData && !discountCurve_.empty())
        specificDiscountCurve = indexOrYieldCurve(market, discountCurve_, configuration);

    // add cashflows from (ql-) additional results in instrument and additional instruments

    std::map<Size, Size> cashflowNumber;

    bool haveEngineCashflows = populateReportDataFromAdditionalResults(result, cashflowNumber, additionalResults(),
        multiplier(), baseCurrency, npvCurrency_, market, specificDiscountCurve, configuration, includePastCashflows,
        window, includeOptionalData);

    for (std::size_t i = 0; i < additionalInstruments_.size(); ++i) {
        haveEngineCashflows = populateReportDataFromAdditionalResults(result, cashflowNumber,
                                  additionalInstruments_[i]->additionalResults(), additionalMultipliers_[i],
                                  baseCurrency, npvCurrency_, market, specificDiscountCurve, configuration,
                                  includePastCashflows, window, includeOptionalData) ||
            haveEngineCashflows;
    }

    // determine offset for leg numbering to avoid conflicting leg numbers from add results and leg-based results

    Size legNoOffset = 0;
    if (includeOptionalData) {
        if (auto l = std::max_element(
                result.begin(), result.end(),
                [](const TradeCashflowReportData& d1, const TradeCashflowReportData& d2) { return d1.legNo < d2.legNo; });
            l != result.end()) {
            legNoOffset = l->legNo;
        }
    }

    // add cashflows from trade legs, if no cashflows were added so far or if a leg is marked as mandatory for cashflows

    for (size_t i = 0; i < legInfo_.size(); i++) {
        const auto& info = legInfo_[i];
        auto cashflowInclusion = info.legCashflowInclusion;

        if (cashflowInclusion == LegCashflowInclusion::Never ||
            (cashflowInclusion == LegCashflowInclusion::IfNoEngineCashflows && haveEngineCashflows))
            continue;

        const QuantLib::Leg& leg = info.leg;
        bool payer = info.legPayer;
        const string& ccy = info.legCurrency;
        Handle<YieldTermStructure> discountCurve, baseDiscountCurve;
        Real fxRateLocalBase = Null<Real>();
        if (includeOptionalData) {
            QL_REQUIRE(!ccy.empty(), "InstrumentWrapper::cashflows(): could not resolve cashflow currency");
            discountCurve =
                specificDiscountCurve.empty() ? market->discountCurve(ccy, configuration) : specificDiscountCurve;
            baseDiscountCurve = market->discountCurve(baseCurrency, configuration);
            fxRateLocalBase = npvCurrency_.empty()
                ? market->fxRate(ccy + baseCurrency, configuration)->value()
                : market->fxRate(npvCurrency_ + baseCurrency, configuration)->value() *
                    market->fxRate(ccy + npvCurrency_, configuration)->value();
        }

        for (size_t j = 0; j < leg.size(); j++) {
            QuantLib::ext::shared_ptr<QuantLib::CashFlow> ptrFlow = leg[j];
            QL_REQUIRE(ptrFlow, "InstrumentWrapper::cashflows(): cashflow is null");
            if (window ? !window->contains(ptrFlow->date()) : (ptrFlow->hasOccurred(asof) && !includePastCashflows))
                continue;

            if (!includeOptionalData) {
                QL_REQUIRE(!ccy.empty(), "InstrumentWrapper::cashflows(): could not resolve cashflow currency");
                result.emplace_back();
                result.back().payDate = ptrFlow->date();
                result.back().amount = (payer ? -1.0 : 1.0) * ptrFlow->amount() * multiplier();
                result.back().currency = ccy;
            } else {
                result.push_back(getCashflowReportData(
                    ptrFlow, payer, multiplier(), baseCurrency, ccy, asof, *discountCurve, fxRateLocalBase,
                    [&market, &configuration](const std::string qualifier) {
                        return *market->swaptionVol(qualifier, configuration);
                    },
                    [&market, &configuration](const std::string qualifier) {
                        return *market->capFloorVol(qualifier, configuration);
                    },
                    std::string(), Null<Real>(), *baseDiscountCurve));
                result.back().cashflowNo = j + 1;
                result.back().legNo = i + legNoOffset;
            }
        }
    }
    return result;
}

VanillaInstrument::VanillaInstrument(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst,
    const std::string& npvCurrency, const std::string& discountCurve, const Real multiplier,
    const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments,
    const std::vector<Real>& additionalMultipliers, std::vector<LegInfo> legInfo)
    : InstrumentWrapper(inst, npvCurrency, discountCurve, multiplier, additionalInstruments, additionalMultipliers,
          std::move(legInfo)) {}

QuantLib::Real VanillaInstrument::NPV() const {
    return getTimedNPV(instrument_) * multiplier() + additionalInstrumentsNPV();
}

const std::map<std::string, QuantLib::ext::any>& VanillaInstrument::additionalResults() const {
    static std::map<std::string, QuantLib::ext::any> empty;
    if (instrument_ == nullptr)
        return empty;
    getTimedNPV(instrument_);
    return instrument_->additionalResults();
}

} // namespace data
} // namespace ore
