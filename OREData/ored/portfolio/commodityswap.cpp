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

#include <ored/utilities/currencyparser.hpp>
#include <ored/portfolio/builders/commodityswap.hpp>
#include <ored/portfolio/commoditylegdata.hpp>
#include <ored/portfolio/commodityswap.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/portfolio/fixingdates.hpp>
#include <ored/portfolio/legdata.hpp>
#include <ored/portfolio/schedule.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/utilities/to_string.hpp>
#include <ql/cashflows/cashflows.hpp>
#include <qle/cashflows/commodityindexedaveragecashflow.hpp>
#include <qle/cashflows/commodityindexedcashflow.hpp>
#include <qle/cashflows/indexedcoupon.hpp>
#include <qle/cashflows/intradaypowercashflow.hpp>
#include <qle/cashflows/nettedcommoditycashflow.hpp>
#include <qle/indexes/commodityindex.hpp>
#include <qle/instruments/currencyswap.hpp>

using namespace ore::data;
using namespace QuantExt;
using namespace QuantLib;
using std::max;

namespace ore {
namespace data {

void CommoditySwap::build(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {

    reset();

    LOG("CommoditySwap::build() called for trade " << id());

    // ISDA taxonomy, assuming Commodity follows the Equity template
    additionalData_["isdaAssetClass"] = string("Commodity");
    additionalData_["isdaBaseProduct"] = string("Swap");
    additionalData_["isdaSubProduct"] = string("Price Return Basic Performance");
    // skip the transaction level mapping for now
    additionalData_["isdaTransaction"] = string("");  

    check();

    // Check if cross-currency
    isXCCY_ = false;
    for (size_t i = 1; i < legData_.size(); ++i) {
        isXCCY_ = isXCCY_ || legData_[i].currency() != legData_[0].currency();
    }

    // Set notional to N/A for now, but reset this for a commodity fixed respectively floating leg below.
    notional_ = Null<Real>();
    notionalCurrency_ = legData_[0].currency();
    npvCurrency_ = envelope().additionalField("TradePnLCurrency", false, legData_[0].currency());
    auto npvCurrency = parseCurrency(npvCurrency_);
    const QuantLib::ext::shared_ptr<Market> market = engineFactory->market();
    QuantLib::ext::shared_ptr<EngineBuilder> builder =
        isXCCY_ ? engineFactory->builder("CrossCurrencyCommoditySwap") : engineFactory->builder("CommoditySwap");
    const string& configuration = builder->configuration(MarketContext::pricing);

    // Build the commodity swap legs
    
    // Build the floating legs first in case we need the quantities to build the fixed legs.
    // Store the floating legs in the map with their "Tag" as key. This allows the fixed leg to find the floating leg 
    // with the matching "Tag" when retrieving the quantities if it needs them. Note the if all the tags are empty, 
    // the map entry gets overwritten and the fixed leg with empty tag matches a random floating leg with empty tag. 
    // This is by design i.e. use tags if you want to link specific legs.
    map<string, Leg> floatingLegs;
    map<string, string> tagToForeignCcy;
    std::vector<Size> legsIdx(legData_.size());
    for (Size t = 0; t < legData_.size(); t++) {
        const auto& legDatum = legData_.at(t);

        const LegType& type = legDatum.legType();
        if (type == LegType::CommodityFixed)
            continue;
        floatingLegIds_.insert(t);
        // Build the leg and add it to legs_
        buildLeg(engineFactory, legDatum, configuration);
        legsIdx[t] = legs_.size() - 1;

        // Only add to map if CommodityFloatingLegData
        if (auto cfld = QuantLib::ext::dynamic_pointer_cast<CommodityFloatingLegData>(legDatum.concreteLegData())) {
            floatingLegs[cfld->tag()] = legs_.back();
            if (!cfld->foreignCurrency().empty())
                tagToForeignCcy[cfld->tag()] = cfld->foreignCurrency();
        } else if (auto ipf = QuantLib::ext::dynamic_pointer_cast<IntradayPowerFloatingLegData>(legDatum.concreteLegData())) {
            floatingLegs[ipf->tag()] = legs_.back();
            if (!ipf->priceCurrency().empty())
                tagToForeignCcy[ipf->tag()] = ipf->priceCurrency();
        }

    }
    DLOG("CommoditySwap::build() built " << floatingLegs.size() << " floating legs for trade " << id());
    // Build any fixed legs skipped above.
    for (Size t = 0; t < legData_.size();  t++) {
        const auto& legDatum = legData_.at(t);

        // take a copy, since we might modify the leg datum below
        auto effLegDatum = legDatum;

        const LegType& type = effLegDatum.legType();
        if (type != LegType::CommodityFixed)
            continue;
        fixedLegIds_.insert(t);
        // Update the commodity fixed leg quantities if necessary.
        auto cfld = QuantLib::ext::dynamic_pointer_cast<CommodityFixedLegData>(effLegDatum.concreteLegData());
        QL_REQUIRE(cfld, "CommodityFixed leg should have valid CommodityFixedLegData");
        if (cfld->quantities().empty()) {

            auto it = floatingLegs.find(cfld->tag());
            QL_REQUIRE(it != floatingLegs.end(), "Did not find a commodity floating leg corresponding to the" <<
                " fixed leg with tag '" << cfld->tag() << "' from which to take the quantities.");

            const Leg& leg = it->second;
            vector<Real> quantities;
            quantities.reserve(leg.size());
            for (const auto& cf : leg) {
                // If more options arise here, may think of visitor to get the commodity notional.
                auto ucf = unpackIndexWrappedCashFlow(cf);
                if (auto cicf = QuantLib::ext::dynamic_pointer_cast<CommodityIndexedCashFlow>(ucf)) {
                    quantities.push_back(cicf->periodQuantity());
                } else if (auto ciacf = QuantLib::ext::dynamic_pointer_cast<CommodityIndexedAverageCashFlow>(ucf)) {
                    quantities.push_back(ciacf->periodQuantity());
                } else if (auto powerCf = QuantLib::ext::dynamic_pointer_cast<IntradayPowerCashFlow>(ucf)) {
                    quantities.push_back(powerCf->periodQuantity());
                } else {
                    QL_FAIL("Expected a commodity indexed cashflow while building commodity fixed" <<
                        " leg quantities for trade " << id() << ".");
                }
            }

            cfld->setQuantities(quantities);
        }
        // overwrite payment dates if pay relative to future expiry of floating leg is specified
        if (effLegDatum.paymentDates().empty() &&
            cfld->commodityPayRelativeTo() == CommodityPayRelativeTo::FutureExpiryDate) {
            auto it = floatingLegs.find(cfld->tag());
            QL_REQUIRE(it != floatingLegs.end(),
                       "Did not find a commodity floating leg correpsonding to the fixed leg with tag '"
                           << cfld->tag() << "' from which to take the payment dates.");
            vector<string> tmp;
            for(auto const& cf: it->second) {
                tmp.push_back(ore::data::to_string(cf->date()));
            }
            effLegDatum.paymentDates() = tmp;
        }
        // Inherit foreignCcy from floating leg if not empty
        auto it = tagToForeignCcy.find(cfld->tag());
        if (it != tagToForeignCcy.end())
            cfld->setForeignCurrency(it->second);

        // Build the leg and add it to legs_
        buildLeg(engineFactory, effLegDatum, configuration);
        legsIdx[t] = legs_.size() - 1;
    }
    DLOG("CommoditySwap::build() built " << legs_.size() << " legs for trade " << id());
    // Reposition the leg-based data to match the original order according to legData_
    vector<Leg> legsTmp;
    vector<bool> legPayersTmp;
    vector<string> legCurrenciesTmp;
    for (const Size idx : legsIdx) {
        legsTmp.push_back(legs_.at(idx));
        legPayersTmp.push_back(legPayers_.at(idx));
        legCurrenciesTmp.push_back(legCurrencies_.at(idx));
    }
    legs_.swap(legsTmp);
    legPayers_.swap(legPayersTmp);
    legCurrencies_.swap(legCurrenciesTmp);

    // If leg has SettlementData, do the fx conversion
    for (Size i = 0; i < legData_.size(); ++i) {
        legs_[i] = fxSettledLeg(legs_[i], legData_[i], engineFactory, configuration);
    }

    if (roundNettedFloatingLegs_) {
        buildNettedLegs(engineFactory, configuration);
    }

    std::vector<Currency> currencies;
    for (const auto& legCurrency : legCurrencies_) {
        currencies.push_back(CurrencyParser::instance().parseCurrencyWithMinors(legCurrency));
    }

    // Create the instrument and assign pricing engine
    QuantLib::ext::shared_ptr<QuantLib::Instrument> swap;
    QuantLib::ext::shared_ptr<PricingEngine> engine;
    if (isXCCY_) {
        swap = QuantLib::ext::make_shared<QuantExt::CurrencySwap>(legs_, legPayers_, currencies);
        auto xccyBuilder = QuantLib::ext::dynamic_pointer_cast<CrossCurrencyCommoditySwapEngineBuilder>(builder);
        QL_REQUIRE(xccyBuilder, "No builder found for CrossCurrencyCommoditySwap " << id());
        engine = xccyBuilder->engine(currencies, npvCurrency, CurrencyParser::instance().parseCurrencyWithMinors(notionalCurrency_));
    } else {
        swap = QuantLib::ext::make_shared<QuantLib::Swap>(legs_, legPayers_);
        auto engineBuilder = QuantLib::ext::dynamic_pointer_cast<CommoditySwapEngineBuilder>(builder);
        QL_REQUIRE(engineBuilder, "No builder found for CommoditySwap " << id());
        engine = engineBuilder->engine(currencies[0], npvCurrency,
                                       envelope().additionalField("discount_curve", false, std::string()));
    }
    swap->setPricingEngine(engine);
    setSensitivityTemplate(*builder);
    addProductModelEngine(*builder);
    instrument_ = QuantLib::ext::make_shared<VanillaInstrument>(swap);
}

const std::map<std::string,QuantLib::ext::any>& CommoditySwap::additionalData() const {
    Size numLegs = legData_.size();
    // use the build time as of date to determine current notionals
    Date asof = Settings::instance().evaluationDate();
    QuantLib::ext::shared_ptr<QuantLib::Swap> swap = QuantLib::ext::dynamic_pointer_cast<QuantLib::Swap>(instrument_->qlInstrument());
    QuantLib::ext::shared_ptr<QuantExt::CurrencySwap> cswap = QuantLib::ext::dynamic_pointer_cast<QuantExt::CurrencySwap>(instrument_->qlInstrument());
    const auto& legs = roundNettedFloatingLegs_ ? originalLegsBeforeNetting_ : legs_;
    
    additionalData_["npvCurrency"] = npvCurrency_;
    additionalData_["isXCCY"] = isXCCY_;

    for (Size i = 0; i < numLegs; ++i) {
        string legID = to_string(i+1);
        additionalData_["legType[" + legID + "]"] = ore::data::to_string(legData_[i].legType());
        additionalData_["isPayer[" + legID + "]"] = legData_[i].isPayer();
        additionalData_["currency[" + legID + "]"] = legData_[i].currency();
        
        if (isXCCY_ && cswap) {
            additionalData_["legNPV[" + legID + "]"] = cswap->legNPV(i);
            additionalData_["legNPVCCY[" + legID + "]"] = cswap->inCcyLegNPV(i);
        } else if (swap && (!roundNettedFloatingLegs_ || fixedLegIds_.count(i) == 1)) {
            Size fixedLegId = roundNettedFloatingLegs_ ? fixedLegIdxAfterNetting_.at(i) : i;
            additionalData_["legNPV[" + legID + "]"] = swap->legNPV(fixedLegId);
        } else
            ALOG("commodity swap underlying instrument not set, skip leg npv reporting");
        for (Size j = 0; j < legs[i].size(); ++j) {
            QuantLib::ext::shared_ptr<CashFlow> flow = legs[i][j];
            if (flow->date() > asof) {
                std::string label = legID + ":" + std::to_string(j + 1);
                // CommodityFloatingLeg consists of indexed or indexed average cash flows
                QuantLib::ext::shared_ptr<CommodityIndexedCashFlow> indexedFlow =
                    QuantLib::ext::dynamic_pointer_cast<CommodityIndexedCashFlow>(unpackIndexWrappedCashFlow(flow));
                if (indexedFlow) {
                    additionalData_["quantity[" + label + "]"] = indexedFlow->quantity();
                    additionalData_["periodQuantity[" + label + "]"] = indexedFlow->periodQuantity();
                    additionalData_["gearing[" + label + "]"] = indexedFlow->gearing();
                    additionalData_["spread[" + label + "]"] = indexedFlow->spread();
                    if (indexedFlow->isAveragingFrontMonthCashflow(asof)) {
                        std::vector<Real> priceVec;
                        std::vector<std::string> indexVec;
                        std::vector<Date> indexExpiryVec, pricingDateVec;
                        double averagePrice = 0;
                        for (const auto& pd : indexedFlow->spotAveragingPricingDates()) {
                            if (pd > asof) {
                                auto index = indexedFlow->index();
                                auto pricingDate = indexedFlow->lastPricingDate();
                                indexVec.push_back(index->name());
                                indexExpiryVec.push_back(index->expiryDate());
                                pricingDateVec.push_back(pd);
                                priceVec.push_back(index->fixing(pricingDate));
                                averagePrice += priceVec.back();
                            }
                            else {
                                auto index = indexedFlow->spotIndex();
                                indexVec.push_back(index->name());
                                indexExpiryVec.push_back(index->expiryDate());
                                pricingDateVec.push_back(pd);
                                priceVec.push_back(index->fixing(pd));
                                averagePrice += priceVec.back();
                            }
                        }
                        averagePrice /= indexedFlow->spotAveragingPricingDates().size();
                        additionalData_["index[" + label + "]"] = indexVec;
                        additionalData_["indexExpiry[" + label + "]"] = indexExpiryVec;
                        additionalData_["price[" + label + "]"] = priceVec;
                        additionalData_["averagePrice[" + label + "]"] = averagePrice;
                        additionalData_["pricingDate[" + label + "]"] = pricingDateVec;
                    }
                    else {
                        additionalData_["index[" + label + "]"] = indexedFlow->index()->name();
                        additionalData_["indexExpiry[" + label + "]"] = indexedFlow->index()->expiryDate();
                        additionalData_["price[" + label + "]"] = indexedFlow->index()->fixing(indexedFlow->pricingDate());
                        additionalData_["pricingDate[" + label + "]"] = to_string(indexedFlow->pricingDate());
                    }
                    additionalData_["paymentDate[" + label + "]"] = to_string(indexedFlow->date());
                }
                QuantLib::ext::shared_ptr<CommodityIndexedAverageCashFlow> indexedAvgFlow =
                    QuantLib::ext::dynamic_pointer_cast<CommodityIndexedAverageCashFlow>(unpackIndexWrappedCashFlow(flow));
                if (indexedAvgFlow) {
                    additionalData_["quantity[" + label + "]"] = indexedAvgFlow->quantity();
                    additionalData_["periodQuantity[" + label + "]"] = indexedAvgFlow->periodQuantity();
                    additionalData_["gearing[" + label + "]"] = indexedAvgFlow->gearing();
                    additionalData_["spread[" + label + "]"] = indexedAvgFlow->spread();
                    std::vector<Real> priceVec;
                    std::vector<Real> weightsVector;
                    std::vector<std::string> indexVec;
                    std::vector<Date> indexExpiryVec, pricingDateVec;
                    const auto& weights = indexedAvgFlow->weights();
                    for (const auto& kv : indexedAvgFlow->indices()) {
                        indexVec.push_back(kv.second->name());
                        indexExpiryVec.push_back(kv.second->expiryDate());
                        pricingDateVec.push_back(kv.first);
                        priceVec.push_back(kv.second->fixing(kv.first));
                        if (!weights.empty()) {
                            auto weight = weights.find(kv.first);
                            // Add null for missing weight, dont throw here
                            weightsVector.push_back(weight != weights.end() ? weight->second : Null<Real>());
                        }
                    }
                    additionalData_["index[" + label + "]"] = indexVec;
                    additionalData_["indexExpiry[" + label + "]"] = indexExpiryVec;
                    additionalData_["price[" + label + "]"] = priceVec;
                    additionalData_["averagePrice[" + label + "]"] = indexedAvgFlow->fixing();
                    additionalData_["pricingDate[" + label + "]"] = pricingDateVec;
                    additionalData_["paymentDate[" + label + "]"] = to_string(indexedAvgFlow->date());
                    if (!weightsVector.empty()) {
                        additionalData_["weights[" + label + "]"] = weightsVector;
                    }
                }
                auto intradayPowerFlow = QuantLib::ext::dynamic_pointer_cast<IntradayPowerCashFlow>(unpackIndexWrappedCashFlow(flow));
                if (intradayPowerFlow) {
                    std::vector<std::string> indexVec;
                    std::vector<Date> indexExpiryVec, pricingDateVec;
                    std::vector<Real> priceVec;
                    std::vector<Real> weightsVector;
                    std::vector<Real> totalDeliveryHoursVec;
                    std::vector<Real> totalMWhVec;
                    auto weights = intradayPowerFlow->weights();
                    for (const auto& [deliveryDate, index] : intradayPowerFlow->indices()) {
                        indexVec.push_back(index->name());
                        indexExpiryVec.push_back(index->deliveryDate());
                        pricingDateVec.push_back(deliveryDate);
                        priceVec.push_back(index->fixing(deliveryDate));
                        if (!weights.empty()) {
                            auto weight = weights.find(deliveryDate);
                            // Add null for missing weight, dont throw here
                            weightsVector.push_back(weight != weights.end() ? weight->second : Null<Real>());
                        }
                        if (index->loadProfile() != nullptr) {
                            totalMWhVec.push_back(index->totalLoadMWh());
                        }
                    }
                    additionalData_["index[" + label + "]"] = indexVec;
                    additionalData_["indexExpiry[" + label + "]"] = indexExpiryVec;
                    additionalData_["price[" + label + "]"] = priceVec;
                    additionalData_["pricingDate[" + label + "]"] = pricingDateVec;
                    additionalData_["periodUnitPrice[" + label + "]"] = intradayPowerFlow->fixing();
                    additionalData_["weights[" + label + "]"] = weightsVector;
                    additionalData_["loadProfileTotalDeliveryHours[" + label + "]"] = totalDeliveryHoursVec;
                    additionalData_["loadProfileTotalMWh[" + label + "]"] = totalMWhVec;
                    additionalData_["periodQuantity[" + label + "]"] = intradayPowerFlow->periodQuantity();
                    additionalData_["gearing[" + label + "]"] = intradayPowerFlow->gearing();
                    additionalData_["spread[" + label + "]"] = intradayPowerFlow->spread();
                }
                // CommodityFixedLeg consists of simple cash flows
                Real flowAmount = 0.0;
                try {
                    flowAmount = flow->amount();
                } catch (std::exception& e) {
                    ALOG("flow amount could not be determined for trade " << id() << ", set to zero: " << e.what());
                }
                additionalData_["amount[" + label + "]"] = flowAmount;
                additionalData_["paymentDate[" + label + "]"] = to_string(flow->date());
            }
        }
        if (legs[i].size() > 0) {
            QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(legs[i][0]);
            if (coupon) {
                Real originalNotional = 0.0;
                try { originalNotional = coupon->nominal(); }
                catch(std::exception& e) {
                    ALOG("original nominal could not be determined for trade " << id() << ", set to zero: " << e.what());
                }
                additionalData_["originalNotional[" + legID + "]"] = originalNotional;
            }
        }
        if (legData_[i].settlementFxIndex().empty()) {
            continue;
        }
        
        additionalData_["fxIndex[" + legID + "]"] = legData_[i].settlementFxIndex();
        for (Size j = 0; j < legs[i].size(); ++j) {
            std::string label = legID + ":" + std::to_string(j + 1);
            QuantLib::ext::shared_ptr<IndexWrappedCashFlow> cf =
                QuantLib::ext::dynamic_pointer_cast<IndexWrappedCashFlow>(legs[i][j]);
            additionalData_["fxIndexFixingDate[" + label + "]"] = cf->fixingDate();
            additionalData_["fxIndexFixing[" + label + "]"] = cf->multiplier();
        }
        additionalData_["payCurrency[" + legID + "]"] = legData_[i].currency();

        // Add netted leg additional data
        if (roundNettedFloatingLegs_ && !nettedLegIds_.empty()) {
            for (const auto& nid : nettedLegIds_) {
                string nettedId = to_string(nid + 1);
                if (swap) {
                    additionalData_["nettedLegPV[" + nettedId + "]"] = swap->legNPV(nid);
                } else if (cswap) {
                    additionalData_["nettedLegPV[" + nettedId + "]"] = cswap->legNPV(nid);
                    additionalData_["nettedLegPVCCY[" + nettedId + "]"] = cswap->inCcyLegNPV(nid);
                } else {
                    ALOG("commodity swap underlying instrument not set, skip netted leg npv reporting");
                }
            }
            if (nettingPrecision_ != Null<Natural>()) {
                additionalData_["nettedLegPrecision"] = static_cast<int>(nettingPrecision_);
            }
        }
    }
    return additionalData_;
}

QuantLib::Real CommoditySwap::notional(NotionalType type) const {
    if (isXCCY_) {
        const string key = (type == NotionalType::IMSchedule) ? "aggregatedNotional" : "currentNotional";
        try {
            return instrument_->qlInstrument(true)->result<Real>(key);
        } catch (const std::exception& e) {
            ALOG("Could not retrieve " << key << " from xccy commodity swap engine for " << id() << ": " << e.what());
            return Null<Real>();
        }
    }

    Date asof = Settings::instance().evaluationDate();
    Real result = QL_MIN_REAL;
    bool found = false;

    if (type == NotionalType::IMSchedule) {
        // if fixed float let, most participants use the fixed leg notional IM Schedule calculation,
        // based on a survey, so we follow this
        if (!fixedLegIds_.empty()) {
            auto legs = roundNettedFloatingLegs_ ? originalLegsBeforeNetting_ : legs_;
            for (const auto& i : fixedLegIds_) {
                Real legAmount = 0.0;
                for (auto cf = CashFlows::nextCashFlow(legs[i], false, asof); cf != legs[i].end(); ++cf) {
                    legAmount += (*cf)->amount();
                    found = true;
                }
                result = std::max(result, legAmount);
            }
        } else {
            // only floating legs, use the max of the leg amounts, use the netted legs if netting is on.
            for (Size i = 0; i < legs_.size(); ++i) {
                Real legAmount = 0.0;
                for (auto cf = CashFlows::nextCashFlow(legs_[i], false, asof); cf != legs_[i].end(); ++cf) {
                    legAmount += (*cf)->amount();
                    found = true;
                }
                result = std::max(result, legAmount);
            }
        }
    } else {
        // default is max current period notional accros all legs (qty * strike/price)
        for (Size i = 0; i < legs_.size(); ++i) {
            auto nextFlow = CashFlows::nextCashFlow(legs_[i], false, asof);
            if (nextFlow != legs_[i].end()) {
                auto amount = (*nextFlow)->amount();
                found = true;
                result = std::max(result, amount);
            }
        }
    }
    if (found)
        return result;

    ALOG("Error retrieving notional for commodity swap " << id() << " as of " << io::iso_date(asof));
    return Null<Real>();
}

std::map<AssetClass, std::set<std::string>>
CommoditySwap::underlyingIndices(const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceDataManager) const {

    std::map<AssetClass, std::set<std::string>> result;

    for (auto ld : legData_) {
        set<string> indices = ld.indices();
        for (auto ind : indices) {
            QuantLib::ext::shared_ptr<Index> index = parseIndex(ind);
            // only handle commodity
            if (auto ci = QuantLib::ext::dynamic_pointer_cast<QuantExt::CommodityIndex>(index)) {
                result[AssetClass::COM].insert(ci->name());
            }
        }
    }
    return result;
}

void CommoditySwap::fromXML(XMLNode* node) {
    DLOG("CommoditySwap::fromXML called");
    Trade::fromXML(node);
    legData_.clear();

    XMLNode* swapNode = XMLUtils::getChildNode(node, "SwapData");
    QL_REQUIRE(swapNode, "No SwapData Node");

    vector<XMLNode*> nodes = XMLUtils::getChildrenNodes(swapNode, "LegData");
    for (Size i = 0; i < nodes.size(); i++) {
        auto ld = createLegData();
        ld->fromXML(nodes[i]);
        legData_.push_back(*ld);
    }

    // Parse the netting configuration
    roundNettedFloatingLegs_ = XMLUtils::getChildValueAsBool(swapNode, "RoundNettedFloatingLegs", false, false);
    if (roundNettedFloatingLegs_ && XMLUtils::getChildNode(swapNode, "NettingPrecision")) {
        nettingPrecision_ = XMLUtils::getChildValueAsInt(swapNode, "NettingPrecision", false, 0);
    } else {
        nettingPrecision_ = Null<Natural>();
    }
}

XMLNode* CommoditySwap::toXML(XMLDocument& doc) const {
    XMLNode* node = Trade::toXML(doc);
    XMLNode* swapNode = doc.allocNode("SwapData");
    XMLUtils::appendNode(node, swapNode);
    
    // Add netting configuration to XML first (to match XSD sequence)
    if (roundNettedFloatingLegs_) {
        XMLUtils::addChild(doc, swapNode, "RoundNettedFloatingLegs", roundNettedFloatingLegs_);
        if (nettingPrecision_ != Null<Natural>()) {
            XMLUtils::addChild(doc, swapNode, "NettingPrecision", static_cast<int>(nettingPrecision_));
        }
    }
    
    // Add LegData elements after netting flags
    for (Size i = 0; i < legData_.size(); i++)
        XMLUtils::appendNode(swapNode, legData_[i].toXML(doc));

    return node;
}

void CommoditySwap::check() const {
    QL_REQUIRE(legData_.size() >= 2, "Expected at least two commodity legs but found " << legData_.size());
}

void CommoditySwap::buildLeg(const QuantLib::ext::shared_ptr<EngineFactory>& ef,
    const LegData& legDatum, const string& configuration) {

    auto legBuilder = ef->legBuilder(legDatum.legType());
    Leg leg = legBuilder->buildLeg(legDatum, ef, requiredFixings_, configuration);
    legs_.push_back(leg);
    legPayers_.push_back(legDatum.isPayer());
    legCurrencies_.push_back(legDatum.currency());

    // Update maturity
    maturity_ = std::max(CashFlows::maturityDate(leg), maturity_);
    if (maturity_ == CashFlows::maturityDate(leg))
        maturityType_ = "Leg Maturity Date";

}

void CommoditySwap::buildNettedLegs(const QuantLib::ext::shared_ptr<EngineFactory>& ef, const string& configuration) {
    DLOG("CommoditySwap::netFloatingFlows() applying netting logic for trade " << id());
    QL_REQUIRE(!floatingLegIds_.empty(), "No floating legs found to net for trade " << id());
    // Backup original legs before netting for transparency
    originalLegsBeforeNetting_.swap(legs_);
    originalLegPayersBeforeNetting_.swap(legPayers_);
    originalLegCurrenciesBeforeNetting_.swap(legCurrencies_);

    vector<Leg> legs;
    vector<bool> legPayers;
    vector<string> legCurrencies;
    
    // Collect fixed legs directly to the result
    for (const auto& fixedLegId: fixedLegIds_) {
        fixedLegIdxAfterNetting_[fixedLegId] = legs.size();
        legs.push_back(originalLegsBeforeNetting_[fixedLegId]);
        legPayers.push_back(originalLegPayersBeforeNetting_[fixedLegId]);
        legCurrencies.push_back(originalLegCurrenciesBeforeNetting_[fixedLegId]);
    }

    // Group floating legs by currency
    map<string, vector<Size>> floatingLegsByCcy;
    for (const auto& i : floatingLegIds_) {
        floatingLegsByCcy[legData_[i].currency()].push_back(i);
    }

    // Create one netted leg per currency group
    for (const auto& [ccy, legIds] : floatingLegsByCcy) {
        // Validate legs within this currency group are compatible for netting
        const Size firstId = legIds.front();
        for (const auto& i : legIds) {
            QL_REQUIRE(originalLegsBeforeNetting_[i].size() == originalLegsBeforeNetting_[firstId].size(),
                       "All floating legs in currency " << ccy << " to be netted must have the same number of cashflows");
            QL_REQUIRE(legData_[i].settlementFxIndex() == legData_[firstId].settlementFxIndex(),
                       "All floating legs in currency " << ccy << " to be netted must have the same FX settlement configuration");
        }

        // Net cashflows for this currency group
        Leg nettedLeg;
        size_t numberCashflows = originalLegsBeforeNetting_[firstId].size();
        for (Size i = 0; i < numberCashflows; ++i) {
            vector<ext::shared_ptr<CommodityCashFlow>> cfs;
            vector<bool> payers;
            for (const auto& legId : legIds) {
                if (auto cf = QuantLib::ext::dynamic_pointer_cast<CommodityCashFlow>(unpackIndexWrappedCashFlow(originalLegsBeforeNetting_[legId][i]))) {
                    cfs.push_back(cf);
                } else{
                    QL_FAIL("NettedCommodityCashFlow: is only supported for commodity cashflows (not intraday power cashflows) for trade " << id() << ".");
                }
                payers.push_back(originalLegPayersBeforeNetting_[legId]);
            }
            nettedLeg.push_back(ext::make_shared<NettedCommodityCashFlow>(cfs, payers, nettingPrecision_));
        }
        // Apply FX Settlement if any
        nettedLeg = fxSettledLeg(nettedLeg, legData_[firstId], ef, configuration);
        legs.push_back(nettedLeg);
        nettedLegIds_.insert(legs.size() - 1);
        legPayers.push_back(false); // Payer flag not relevant for netted leg
        legCurrencies.push_back(ccy);
        DLOG("CommoditySwap::netFloatingFlows() created netted leg for currency " << ccy
             << " from " << legIds.size() << " floating legs");
    }
    
    legs_.swap(legs);
    legPayers_.swap(legPayers);
    legCurrencies_.swap(legCurrencies);

    DLOG("CommoditySwap::netFloatingFlows() completed netting: " << legs_.size() << " final legs for trade " << id());
}


QuantLib::Leg CommoditySwap::fxSettledLeg(const QuantLib::Leg& leg, const ore::data::LegData& legData,
                                                      const QuantLib::ext::shared_ptr<ore::data::EngineFactory>& engineFactory,
                                                      const std::string& configuration) {
    if (legData.settlementFxIndex().empty()) {
        return leg; // No FX settlement needed
    }

    QuantLib::ext::shared_ptr<QuantExt::FxIndex> fxIndex = parseFxIndex(legData.settlementFxIndex());
    std::string foreignCcy;
    if (auto ld = QuantLib::ext::dynamic_pointer_cast<CommodityFixedLegData>(legData.concreteLegData()))
        foreignCcy = ld->foreignCurrency();
    else if (auto ld = QuantLib::ext::dynamic_pointer_cast<CommodityFloatingLegData>(legData.concreteLegData()))
        foreignCcy = ld->foreignCurrency();
    else if (auto ld = QuantLib::ext::dynamic_pointer_cast<IntradayPowerFloatingLegData>(legData.concreteLegData()))
        foreignCcy = ld->priceCurrency();
    else
        QL_FAIL("Unsupported leg data type for FX settlement in trade " << id());

    fxIndex = buildFxIndex(legData.settlementFxIndex(), legData.currency(), foreignCcy,
                          engineFactory->market(), configuration);

    Leg legFxConverted;
    for (auto& cf : leg) {
        Date fixingDate = legData.settlementFxFixingDate().empty() ? cf->date() : parseDate(legData.settlementFxFixingDate());
        Date adjustedFixingDate = fxIndex->fixingCalendar().adjust(fixingDate, Preceding);
        requiredFixings_.addFixingDate(adjustedFixingDate, legData.settlementFxIndex());
        DLOG("FX index fixing for cash settlement in " << fxIndex->name() << " with fixing date "
                                                       << io::iso_date(fixingDate)
                                                       << " added to required fixings for trade " << id());

        legFxConverted.push_back(
            ext::make_shared<QuantExt::IndexWrappedCashFlow>(cf, 1.0, fxIndex, adjustedFixingDate));
    }

    return legFxConverted;
}

} // namespace data
} // namespace ore
