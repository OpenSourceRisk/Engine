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

#include <ored/portfolio/structuredtradewarning.hpp>
#include <ored/portfolio/trade.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/portfolio/premiumdata.hpp>
#include <ored/portfolio/tradefactory.hpp>
#include <ored/utilities/indexnametranslator.hpp>
#include <ored/utilities/marketdata.hpp>
#include <ored/utilities/to_string.hpp>
#include <ored/portfolio/cashflowutils.hpp>
#include <ored/portfolio/builders/payment.hpp>

#include <qle/cashflows/equitycouponpricer.hpp>
#include <qle/cashflows/fxlinkedcashflow.hpp>
#include <qle/cashflows/indexedcoupon.hpp>
#include <qle/instruments/cashflowresults.hpp>
#include <qle/instruments/payment.hpp>
#include <qle/pricingengines/paymentdiscountingengine.hpp>

namespace ore {
namespace data {

using ore::data::XMLUtils;
using namespace QuantExt;

namespace {

bool appendCashflowValuesFromAdditionalResults(std::vector<TradeCashflowValue>& result,
                                               const std::map<std::string, QuantLib::ext::any>& addResults,
                                               const Real multiplier, const std::string& npvCurrency,
                                               const CashflowWindow& window) {
    bool haveEngineCashflows = false;
    auto lower = addResults.lower_bound("cashFlowResults");
    auto upper = addResults.lower_bound("cashFlowResults_:");
    for (auto cashFlowResults = lower; cashFlowResults != upper; ++cashFlowResults) {
        QL_REQUIRE(cashFlowResults->second.type() == typeid(std::vector<CashFlowResults>),
                   "internal error: cashflowResults type does not match CashFlowResults: '"
                       << cashFlowResults->second.type().name() << "'");
        const auto& values = QuantLib::ext::any_cast<const std::vector<CashFlowResults>&>(cashFlowResults->second);
        haveEngineCashflows = haveEngineCashflows || !values.empty();
        for (const auto& value : values) {
            if (!window.contains(value.payDate))
                continue;
            const std::string currency = value.currency.empty() ? npvCurrency : value.currency;
            QL_REQUIRE(!currency.empty(), "Trade::cashflowValues(): could not resolve cashflow currency");
            result.push_back({value.payDate,
                              value.amount == Null<Real>() ? Null<Real>() : value.amount * multiplier,
                              currency});
        }
    }
    return haveEngineCashflows;
}

} // namespace

void Trade::fromXML(XMLNode* node) {
    XMLUtils::checkAnyNode(node, {"Trade", "SubTrade"});
    std::vector<string> names = {"TradeType", "SubTradeType"};
    tradeType_ = XMLUtils::getAnyChildValue(node, names, true);
    if (XMLNode* envNode = XMLUtils::getChildNode(node, "Envelope")) {
        envelope_.fromXML(envNode);
    }
    tradeActions_.clear();
    XMLNode* taNode = XMLUtils::getChildNode(node, "TradeActions");
    if (taNode)
        tradeActions_.fromXML(taNode);
}

XMLNode* Trade::toXML(XMLDocument& doc) const {
    // Crete Trade Node with Id attribute.
    XMLNode* node = doc.allocNode(isSubTrade() ? "SubTrade" : "Trade");
    QL_REQUIRE(node, "Failed to create trade node");
    XMLUtils::addAttribute(doc, node, "id", id_);
    XMLUtils::addChild(doc, node, isSubTrade() ? "SubTradeType" : "TradeType", tradeType_);
    XMLUtils::appendNode(node, envelope_.toXML(doc));
    if (!tradeActions_.empty())
        XMLUtils::appendNode(node, tradeActions_.toXML(doc));
    return node;
}

Date Trade::addPremiums(std::vector<QuantLib::ext::shared_ptr<Instrument>>& addInstruments,
                        std::vector<Real>& addMultipliers, const Real tradeMultiplier, const PremiumData& premiumData,
                        const Real premiumMultiplier, const Currency& tradeCurrency, const string& discountCurve,
                        const QuantLib::ext::shared_ptr<EngineFactory>& factory, const string& configuration,
                        const QuantLib::ext::shared_ptr<EngineBuilder>& originatingBuilder) {

    Date latestPremiumPayDate = Date::minDate();

    if (premiumData.premiumData().empty())
        return latestPremiumPayDate;

    // override settlement lag and calendar with what the originating builder uses, if this builder is given
    auto engineFactoryOverride = QuantLib::ext::make_shared<EngineFactory>(*factory);
    if (originatingBuilder != nullptr) {
        auto isPayment = [](const std::string& s) { return s == "Payment"; };
        std::vector<EngineFactory::ParameterOverride> engineOverrides;
        auto origSettlementLag = originatingBuilder->getSettlementLag();
        engineOverrides.push_back(
            EngineFactory::ParameterOverride{*originatingBuilder->tradeTypes().begin(),
                                             isPayment,
                                             {{"SettlementLag", ore::data::to_string(origSettlementLag.first)},
                                              {"SettlementCalendar", origSettlementLag.second.name()}}});
        engineFactoryOverride->setEngineParameterOverrides(engineOverrides);
    }

    for (auto const& d : premiumData.premiumData()) {
        QL_REQUIRE(d.amount != Null<Real>(), "Trade contains invalid premium data.");

        Currency premiumCurrency = parseCurrencyWithMinors(d.ccy);
        Real premiumAmount = convertMinorToMajorCurrency(d.ccy, d.amount);
        Currency payCurrency = d.payCurrency.empty() ? premiumCurrency : parseCurrencyWithMinors(d.payCurrency);
        QuantLib::ext::shared_ptr<QuantExt::FxIndex> fxIndex;
        std::optional<QuantLib::Date> fixingDate;
        if (payCurrency != premiumCurrency) {
            QL_REQUIRE(!d.fxIndex.empty(), "Trade contains premium data with premium currency " << premiumCurrency
                                                  << " and cash settlement payment currency " << payCurrency
                                                  << ", but no FX index is provided for conversion.");
            auto ind = parseFxIndex(d.fxIndex);
            fxIndex = buildFxIndex(d.fxIndex, payCurrency.code(), premiumCurrency.code(), factory->market(),
                                   configuration, true);
            if (!d.fixingDate.empty()) {
                fixingDate = parseDate(d.fixingDate);
            }
        }
        auto fee = QuantLib::ext::make_shared<QuantExt::Payment>(premiumAmount, premiumCurrency, d.payDate, payCurrency,
                                                                 fxIndex, fixingDate);
        addMultipliers.push_back(premiumMultiplier);

        auto builder = ext::dynamic_pointer_cast<PaymentEngineBuilder>(engineFactoryOverride->builder("Payment"));
        QL_REQUIRE(builder, "internal error, could not cast builder to PaymentEngineBuilder");
        fee->setPricingEngine(builder->engine(payCurrency, tradeCurrency, discountCurve));
        addInstruments.push_back(fee);

        /* Add a trade leg for cash flow reporting, divide the amount by the multiplier, because the leg entries
           are multiplied with the trade multiplier in the cashflow report (and if used elsewhere) */
        if (premiumCurrency != payCurrency) {
            auto fxFixingDate = fixingDate ? fixingDate.value() : fxIndex->fixingDate(fee->cashFlow()->date());
            legs_.push_back(Leg(1, QuantLib::ext::make_shared<QuantExt::FXLinkedTypedCashFlow>(
                                       fee->cashFlow()->date(), fxFixingDate,
                                       fee->cashFlow()->amount() * premiumMultiplier / tradeMultiplier, fxIndex,
                                       QuantExt::TypedCashFlow::Type::Premium)));
        } else {
            legs_.push_back(Leg(1, QuantLib::ext::make_shared<QuantExt::TypedCashFlow>(
                                       fee->cashFlow()->amount() * premiumMultiplier / tradeMultiplier,
                                       fee->cashFlow()->date(), QuantExt::TypedCashFlow::Type::Premium)));
        }
        legCurrencies_.push_back(fee->currency().code());
        // premium * premiumMultiplier reflects the correct pay direction, set payer to false therefore
        legPayers_.push_back(false);

        legCashflowInclusion_[legs_.size() - 1] = Trade::LegCashflowInclusion::Always;

        // update latest premium pay date
        latestPremiumPayDate = std::max(latestPremiumPayDate, d.payDate);

        DLOG("added fee " << d.amount << " " << d.ccy << " payable on " << d.payDate << " to trade");
    }

    return latestPremiumPayDate;
}

void Trade::validate() const {
    QL_REQUIRE(id_ != "", "Trade id has not been set.");
    QL_REQUIRE(tradeType_ != "", "Trade id has not been set.");
    QL_REQUIRE(instrument_ || legs_.size() > 0,
               "Trade " << id_ << " requires either QuantLib instruments or legs to be created.");
    QL_REQUIRE(npvCurrency_ != "", "NPV currency has not been set for trade " << id_ << ".");
    // QL_REQUIRE(notional_ != Null<Real>(), "Notional has not been set for trade " << id_ << ".");
    // QL_REQUIRE(notionalCurrency_ != "", "Notional currency has not been set for trade " << id_ << ".");
    QL_REQUIRE(maturity_ != Null<Date>(), "Maturity not set for trade " << id_ << ".");    
    QL_REQUIRE(envelope_.initialized(), "Envelope not set for trade " << id_ << ".");
    if (legs_.size() > 0) {
        QL_REQUIRE(legs_.size() == legPayers_.size(),
                   "Inconsistent number of pay/receive indicators for legs in trade " << id_ << ".");
        QL_REQUIRE(legs_.size() == legCurrencies_.size(),
                   "Inconsistent number of leg currencies for legs in trade " << id_ << ".");
    }
}

void Trade::setEnvelope(const Envelope& envelope) {
    envelope_ = envelope;
}

void Trade::setAdditionalData(const std::map<std::string, QuantLib::ext::any>& additionalData) {
    additionalData_ = additionalData;
}

void Trade::reset() {
    // save accumulated timings from wrapper to trade before resetting
    if (instrument_ != nullptr) {
        savedNumberOfPricings_ += instrument_->getNumberOfPricings();
        savedCumulativePricingTime_ += instrument_->getCumulativePricingTime();
    }
    // reset build status
    setBuilt(false);
    // reset members
    instrument_ = QuantLib::ext::shared_ptr<InstrumentWrapper>();
    legs_.clear();
    legCurrencies_.clear();
    legPayers_.clear();
    npvCurrency_.clear();
    notional_ = Null<Real>();
    notionalCurrency_.clear();
    legCashflowInclusion_.clear();
    maturity_ = Date();
    maturityType_.clear();
    issuer_.clear();
    requiredFixings_.clear();
    sensitivityTemplate_.clear();
    sensitivityTemplateSet_ = false;
    productModelEngine_.clear();
    additionalData_.clear();
}
    
const std::map<std::string, QuantLib::ext::any>& Trade::additionalData() const { return additionalData_; }

std::string Trade::maturityMessage(const QuantLib::Date& asof) const {
    std::string maturityType = maturityType_.empty() ? "" : maturityType_;
    return "Trade is Matured. " + maturityType + " [" + ore::data::to_string(maturity_) + "]" + " is On or Before Valuation Date.";
}

void Trade::setLegBasedAdditionalData(const Size i, Size resultLegId) const {
    if (legs_.size() < i + 1)
        return;
    Date asof = Settings::instance().evaluationDate();
    string legID = std::to_string(resultLegId == Null<Size>() ? i + 1 : resultLegId);
    for (Size j = 0; j < legs_[i].size(); ++j) {
        QuantLib::ext::shared_ptr<CashFlow> flow = legs_[i][j];
        QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(flow);
        auto date = (coupon) ? coupon->accrualEndDate() : flow->date();
        if (date > asof) {
        // pick flow with the earliest future accrual period end date on this leg
            Real flowAmount = 0.0;
            try {
                flowAmount = flow->amount();
            } catch (std::exception& e) {
                ALOG("flow amount could not be determined for trade " << id() << ", set to zero: " << e.what());
            }
            additionalData_["amount[" + legID + "]"] = flowAmount;
            additionalData_["paymentDate[" + legID + "]"] = ore::data::to_string(flow->date());
            //QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(flow);
            if (coupon) {
                Real currentNotional = 0;
                try {
                    currentNotional = coupon->nominal();
                } catch (std::exception& e) {
                    ALOG("current notional could not be determined for trade " << id()
                                                                               << ", set to zero: " << e.what());
                }
                additionalData_["currentNotional[" + legID + "]"] = currentNotional;

                Real rate = 0;
                try {
                    rate = coupon->rate();
                } catch (std::exception& e) {
                    ALOG("coupon rate could not be determined for trade " << id() << ", set to zero: " << e.what());
                }
                additionalData_["rate[" + legID + "]"] = rate;

                if (auto frc = QuantLib::ext::dynamic_pointer_cast<FloatingRateCoupon>(flow)) {
                    additionalData_["index[" + legID + "]"] = frc->index()->name();
                    additionalData_["spread[" + legID + "]"] = frc->spread();
                }

                if (auto cpic = QuantLib::ext::dynamic_pointer_cast<QuantExt::CPICoupon>(flow)) {
                    Real baseCPI;
                    baseCPI = cpic->baseCPI();
                    if (baseCPI == Null<Real>()) {
                        try {
                            baseCPI =
                                QuantLib::CPI::laggedFixing(cpic->cpiIndex(), cpic->baseDate() + cpic->observationLag(),
                                                            cpic->observationLag(), cpic->observationInterpolation());
                        } catch (std::exception&) {
                            ALOG("CPICoupon baseCPI could not be interpolated for additional results for trade " << id()
                                                                                                             << ".")
                        }
                    }

                    additionalData_["baseCPI[" + legID + "]"] = baseCPI;
                } else if (auto cpicf = QuantLib::ext::dynamic_pointer_cast<QuantLib::CPICashFlow>(flow)) {
                    Real baseCPI;
                    baseCPI = cpicf->baseFixing();
                    if (baseCPI == Null<Real>()) {
                        try {
                            baseCPI = QuantLib::CPI::laggedFixing(cpicf->cpiIndex(),
                                                                  cpicf->baseDate() + cpicf->observationLag(),
                                                                  cpicf->observationLag(), cpicf->interpolation());
                        } catch (std::exception&) {
                            ALOG("CPICashFlow baseCPI could not be interpolated for additional results for trade " << id()
                                                                                                               << ".")
                        }
                    }

                    additionalData_["baseCPI[" + legID + "]"] = baseCPI;
                }
            }
            break;
        }
    }
    if (legs_[i].size() > 0) {
        QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(legs_[i][0]);
        if (coupon) {
            Real originalNotional = 0.0;
            try {
                originalNotional = coupon->nominal();
            } catch (std::exception& e) {
                ALOG("original nominal could not be determined for trade " << id() << ", set to zero: " << e.what());
            }
            additionalData_["originalNotional[" + legID + "]"] = originalNotional;
            if (auto eqc = QuantLib::ext::dynamic_pointer_cast<QuantExt::EquityCoupon>(coupon)) {
                Real quantity = eqc->quantity();
                if (quantity == Null<Real>()) {
                    if (eqc->legInitialNotional() != Null<Real>() && eqc->initialPrice() != Null<Real>()) {
                        quantity = eqc->legInitialNotional() / eqc->initialPrice();
                    }
                }

                additionalData_[(eqc->notionalReset() ? "quantity[" : "initialQuantity[") + legID + "]"] = quantity;

                Real currentPrice = Null<Real>();
                if (eqc->equityCurve()->isValidFixingDate(asof)) {
                    currentPrice = eqc->equityCurve()->equitySpot()->value();
                }
                if (currentPrice != Null<Real>() && originalNotional != Null<Real>() && !eqc->notionalReset()) {
                    additionalData_["currentQuantity" + legID + "]"] = originalNotional / currentPrice;
                }
            }
        }
    }
    for (Size j = 0; j < legs_[i].size(); ++j) {
        QuantLib::ext::shared_ptr<CashFlow> flow = legs_[i][j];
        if (flow->date() > asof) {
            Size k = 0;
            for (auto const& [fixingDate, index, multiplier] :
                 QuantExt::getIndexedCouponOrCashFlowFixingDetails(flow)) {
                auto label = "[" + legID + "][" + std::to_string(j) + "][" + std::to_string(k) + "]";
                additionalData_["indexingFixingDate" + label] = fixingDate;
                additionalData_["indexingIndex" + label] =
                    index == nullptr ? "na" : IndexNameTranslator::instance().oreName(index->name());
                additionalData_["indexingMultiplier" + label] = multiplier;
            }
        }
    }
}

void Trade::setSensitivityTemplate(const EngineBuilder& builder) {
    sensitivityTemplate_ = builder.engineParameter("SensitivityTemplate", {}, false, std::string());
    sensitivityTemplateSet_ = true;
}

void Trade::setSensitivityTemplate(const std::string& id) {
    sensitivityTemplate_ = id;
    sensitivityTemplateSet_ = true;
}

const std::string& Trade::sensitivityTemplate() const {
    if (!sensitivityTemplateSet_) {
        StructuredTradeWarningMessage(
            id(), tradeType(), "No valid sensitivty template.",
            "Either build() was not called, or the trade builder did not set the sensitivity template.")
            .log();
    }
    return sensitivityTemplate_;
}

const std::set<std::tuple<std::set<std::string>, std::string, std::string>>& Trade::productModelEngine() const {
    return productModelEngine_;
}

void Trade::addProductModelEngine(const EngineBuilder& builder) {
    productModelEngine_.insert(std::make_tuple(builder.tradeTypes(), builder.model(), builder.engine()));
    updateProductModelEngineAdditionalData();
}

void Trade::addProductModelEngine(
    const std::set<std::tuple<std::set<std::string>, std::string, std::string>>& productModelEngine) {
    productModelEngine_.insert(productModelEngine.begin(), productModelEngine.end());
    updateProductModelEngineAdditionalData();
}

void Trade::updateProductModelEngineAdditionalData() {
    Size counter = 0;
    for (auto const& [p, m, e] : productModelEngine_) {
        std::string suffix = productModelEngine_.size() > 1 ? "[" + std::to_string(counter) + "]" : std::string();
        if (p.size() == 1) {
            additionalData_["PricingConfigProductType" + suffix] = *p.begin();
        } else {
            additionalData_["PricingConfigProductType" + suffix] = std::vector<std::string>(p.begin(), p.end());
        }
        additionalData_["PricingConfigModel" + suffix] = m;
        additionalData_["PricingConfigEngine" + suffix] = e;
        ++counter;
    }
}

std::vector<TradeCashflowReportData> Trade::cashflows(const std::string& baseCurrency,
                                                      const QuantLib::ext::shared_ptr<ore::data::Market>& market,
                                                      const std::string& configuration,
                                                      const bool includePastCashflows) const {
    std::vector<TradeCashflowReportData> result;

    QL_REQUIRE(market, "Trade::cashflows(): market is required.");

    Date asof = Settings::instance().evaluationDate();

    string specificDiscountStr = envelope().additionalField("discount_curve", false);
    Handle<YieldTermStructure> specificDiscountCurve;
    if (!specificDiscountStr.empty())
        specificDiscountCurve = indexOrYieldCurve(market, specificDiscountStr, configuration);

    Real multiplier = instrument()->multiplier() * instrument()->multiplier2();

    // add cashflows from (ql-) additional results in instrument and additional instruments

    std::map<Size, Size> cashflowNumber;

    populateReportDataFromAdditionalResults(result, cashflowNumber, instrument()->additionalResults(), multiplier,
                                            baseCurrency, npvCurrency(), market, specificDiscountCurve, configuration,
                                            includePastCashflows);

    for (std::size_t i = 0; i < instrument()->additionalInstruments().size(); ++i) {
        populateReportDataFromAdditionalResults(result, cashflowNumber,
                                                instrument()->additionalInstruments()[i]->additionalResults(),
                                                instrument()->additionalMultipliers()[i], baseCurrency, npvCurrency(),
                                                market, specificDiscountCurve, configuration, includePastCashflows);
    }

    // determine offset for leg numbering to avoid conflicting leg numbers from add results and leg-based results

    Size legNoOffset = 0;
    if (auto l = std::max_element(
            result.begin(), result.end(),
            [](const TradeCashflowReportData& d1, const TradeCashflowReportData& d2) { return d1.legNo < d2.legNo; });
        l != result.end()) {
        legNoOffset = l->legNo;
    }

    // add cashflows from trade legs, if no cashflows were added so far or if a leg is marked as mandatory for cashflows

    bool haveEngineCashflows = !result.empty();
    for (size_t i = 0; i < legs().size(); i++) {
        Trade::LegCashflowInclusion cashflowInclusion = Trade::LegCashflowInclusion::IfNoEngineCashflows;
        if (auto incl = legCashflowInclusion().find(i); incl != legCashflowInclusion().end()) {
            cashflowInclusion = incl->second;
        }

        if (cashflowInclusion == Trade::LegCashflowInclusion::Never ||
            (cashflowInclusion == Trade::LegCashflowInclusion::IfNoEngineCashflows && haveEngineCashflows))
            continue;

        const QuantLib::Leg& leg = legs()[i];
        bool payer = legPayers()[i];

        string ccy = legCurrencies()[i];

        Handle<YieldTermStructure> discountCurve = specificDiscountCurve;
        if (discountCurve.empty()) 
            discountCurve = market->discountCurve(ccy, configuration);
            
        Handle<YieldTermStructure> baseDiscountCurve = market->discountCurve(baseCurrency, configuration);

        auto fxRateCcyBase = market->fxRate(npvCurrency_ + baseCurrency, configuration)->value();
        auto fxRateLocalCcy = market->fxRate(ccy + npvCurrency_, configuration)->value();
        auto fxRateLocalBase = fxRateCcyBase * fxRateLocalCcy;

        for (size_t j = 0; j < leg.size(); j++) {
            QuantLib::ext::shared_ptr<QuantLib::CashFlow> ptrFlow = leg[j];
            if (!ptrFlow->hasOccurred(asof) || includePastCashflows) {
                result.push_back(getCashflowReportData(
                    ptrFlow, payer, multiplier, baseCurrency, ccy, asof,
                    specificDiscountCurve.empty() ? *discountCurve : *specificDiscountCurve, 
                    fxRateLocalBase,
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

std::vector<TradeCashflowValue> Trade::cashflowValues(const CashflowWindow& window) const {
    std::vector<TradeCashflowValue> result;
    const Real multiplier = instrument()->multiplier() * instrument()->multiplier2();

    bool haveEngineCashflows = appendCashflowValuesFromAdditionalResults(
        result, instrument()->additionalResults(), multiplier, npvCurrency(), window);
    for (std::size_t i = 0; i < instrument()->additionalInstruments().size(); ++i) {
        haveEngineCashflows =
            appendCashflowValuesFromAdditionalResults(result,
                                                      instrument()->additionalInstruments()[i]->additionalResults(),
                                                      instrument()->additionalMultipliers()[i], npvCurrency(), window) ||
            haveEngineCashflows;
    }

    for (Size i = 0; i < legs().size(); ++i) {
        LegCashflowInclusion inclusion = LegCashflowInclusion::IfNoEngineCashflows;
        if (auto configured = legCashflowInclusion().find(i); configured != legCashflowInclusion().end())
            inclusion = configured->second;
        if (inclusion == LegCashflowInclusion::Never ||
            (inclusion == LegCashflowInclusion::IfNoEngineCashflows && haveEngineCashflows))
            continue;

        for (const auto& cashflow : legs()[i]) {
            QL_REQUIRE(cashflow, "Trade::cashflowValues(): cashflow is null");
            if (!window.contains(cashflow->date()))
                continue;
            QL_REQUIRE(!legCurrencies()[i].empty(), "Trade::cashflowValues(): could not resolve cashflow currency");
            result.push_back({cashflow->date(), (legPayers()[i] ? -1.0 : 1.0) * cashflow->amount() * multiplier,
                              legCurrencies()[i]});
        }
    }
    return result;
}

} // namespace data
} // namespace ore
