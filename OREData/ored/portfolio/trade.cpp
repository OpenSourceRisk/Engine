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

#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/currencyparser.hpp>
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
#include <qle/instruments/payment.hpp>
#include <qle/pricingengines/paymentdiscountingengine.hpp>

namespace ore {
namespace data {

using ore::data::XMLUtils;
using namespace QuantExt;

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

void Trade::validate() const {
    QL_REQUIRE(id_ != "", "Trade id has not been set.");
    QL_REQUIRE(tradeType_ != "", "Trade id has not been set.");
    QL_REQUIRE(instrument_, "Trade " << id_ << " requires an instrument wrapper to be created.");
    QL_REQUIRE(npvCurrency_ != "", "NPV currency has not been set for trade " << id_ << ".");
    // QL_REQUIRE(notional_ != Null<Real>(), "Notional has not been set for trade " << id_ << ".");
    // QL_REQUIRE(notionalCurrency_ != "", "Notional currency has not been set for trade " << id_ << ".");
    QL_REQUIRE(maturity_ != Null<Date>(), "Maturity not set for trade " << id_ << ".");    
    QL_REQUIRE(envelope_.initialized(), "Envelope not set for trade " << id_ << ".");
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
    npvCurrency_.clear();
    notional_ = Null<Real>();
    notionalCurrency_.clear();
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
    if (!instrument_ || instrument_->legInfo().size() <= i)
        return;
    const auto& leg = instrument_->legInfo()[i].leg;
    Date asof = Settings::instance().evaluationDate();
    string legID = std::to_string(resultLegId == Null<Size>() ? i + 1 : resultLegId);
    for (Size j = 0; j < leg.size(); ++j) {
        QuantLib::ext::shared_ptr<CashFlow> flow = leg[j];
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
    if (!leg.empty()) {
        QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(leg[0]);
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
    for (Size j = 0; j < leg.size(); ++j) {
        QuantLib::ext::shared_ptr<CashFlow> flow = leg[j];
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

} // namespace data
} // namespace ore
