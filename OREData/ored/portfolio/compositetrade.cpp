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

#include <ored/portfolio/compositetrade.hpp>
#include <ored/portfolio/compositeinstrumentwrapper.hpp>
#include <ored/portfolio/optionwrapper.hpp>
#include <ored/portfolio/referencedata.hpp>
#include <ored/portfolio/structuredtradeerror.hpp>
#include <ored/portfolio/tradefactory.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/to_string.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/portfolio/cashflowutils.hpp>

#include <boost/algorithm/string/case_conv.hpp>

using ore::data::XMLUtils;

namespace ore {
namespace data {

void CompositeTrade::build(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {
    DLOG("Building Composite Trade: " << id());
    npvCurrency_ = currency_;
    fxRates_.clear();
    fxRatesNotional_.clear();
    legs_.clear();
    legPayers_.clear();
    legCurrencies_.clear();

    populateFromReferenceData(engineFactory->referenceData());

    fxRates_.resize(trades_.size(), Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(1.0)));
    fxRatesNotional_.resize(trades_.size(), Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(1.0)));

    std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>> componentWrappers;

    for (Size i = 0; i < trades_.size(); i++) {
        const auto& trade = trades_[i];

        trade->reset();
        trade->build(engineFactory);
        trade->validate();

        if (sensitivityTemplate_.empty())
            setSensitivityTemplate(trade->sensitivityTemplate());

        if (trade->npvCurrency() != npvCurrency_)
            fxRates_[i] = engineFactory->market()->fxRate(trade->npvCurrency() + npvCurrency_);

        if (trade->notionalCurrency().empty()) {
            // trade is not guaranteed to provide a non-null notional, but if it does we require a notional currency
            if (trade->notional() != Null<Real>()) {
                StructuredTradeErrorMessage(trade, "Error building composite trade '" + id() + "'",
                                            "Component trade '" + trade->id() +
                                                "' does not provide notional currency for notional " +
                                                std::to_string(trade->notional()) + ". Assuming " + npvCurrency_ + ".")
                    .log();
            }
        } else if (trade->notionalCurrency() != npvCurrency_)
            fxRatesNotional_[i] = engineFactory->market()->fxRate(trade->notionalCurrency() + npvCurrency_);

        QuantLib::ext::shared_ptr<InstrumentWrapper> instrumentWrapper = trade->instrument();

        if (indexQuantity_ != Null<Real>()) {
            // Override the multiplier with indexQuantity_, accounting for option long/short direction
            Real effectiveMultiplier = indexQuantity_;
            if (auto optionWrapper = QuantLib::ext::dynamic_pointer_cast<ore::data::OptionWrapper>(instrumentWrapper)) {
                effectiveMultiplier *= optionWrapper->isLong() ? 1.0 : -1.0;
            }
            componentWrappers.push_back(QuantLib::ext::make_shared<VanillaInstrument>(
                instrumentWrapper->qlInstrument(), effectiveMultiplier, instrumentWrapper->additionalInstruments(),
                instrumentWrapper->additionalMultipliers()));
        } else {
            componentWrappers.push_back(instrumentWrapper);
        }

        // For cashflows
        legs_.insert(legs_.end(), trade->legs().begin(), trade->legs().end());
        legPayers_.insert(legPayers_.end(), trade->legPayers().begin(), trade->legPayers().end());
        legCurrencies_.insert(legCurrencies_.end(), trade->legCurrencies().begin(), trade->legCurrencies().end());

        maturity_ = std::max(maturity_, trade->maturity());
        if (maturity_ == trade->maturity())
            maturityType_ = trade->id() + "Maturity";
    }
    instrument_ = QuantLib::ext::make_shared<CompositeInstrumentWrapper>(componentWrappers, fxRates_);

    notionalCurrency_ = npvCurrency_;

    // set required fixings
    for (auto const& t : trades_)
        requiredFixings_.addData(t->requiredFixings());
}

QuantLib::Real CompositeTrade::notional(NotionalType type) const {
    vector<Real> notionals;
    // trade is not guaranteed to provide a non-null notional
    for (const QuantLib::ext::shared_ptr<Trade>& trade : trades_)
        notionals.push_back(trade->notional(type) != Null<Real>() ? trade->notional(type) : 0.0);

    // need to convert the component notionals to the composite currency.
    QL_REQUIRE(notionals.size() == fxRates_.size(), "Size mismatch between notionals and fxRates");
    auto notionalConverter = [](const Real ntnl, const Handle<Quote>& fx) { return (ntnl * fx->value()); };
    std::transform(begin(notionals), end(notionals), begin(fxRates_), begin(notionals), notionalConverter);
    return calculateNotional(notionals);
}

void CompositeTrade::fromXML(XMLNode* node) {
    
    QL_REQUIRE("CompositeTrade" == XMLUtils::getAnyChildValue(node, {"TradeType", "SubTradeType"}, true),
               "Wrong trade type in composite trade builder.");
    Trade::fromXML(node);
    this->id() = XMLUtils::getAttribute(node, "id");
    // We read the data particular to composite trades
    XMLNode* compNode = XMLUtils::getChildNode(node, "CompositeTradeData");
    QL_REQUIRE(compNode, "Could not find CompositeTradeData node.");
    currency_ = XMLUtils::getChildValue(compNode, "Currency", true);
    // The notional logic is as follows:
    // If the notional override is specified then it is used, regardless of the "NotionalCalculation" field
    // Otherwise we calculate the notional as per the calculation specified
    if (XMLUtils::getChildNode(compNode, "NotionalOverride") != nullptr) {
        notionalOverride_ = XMLUtils::getChildValueAsDouble(compNode, "NotionalOverride");
        QL_REQUIRE(notionalOverride_ >= 0, "Non-negative notional expected.");
        DLOG("Using override notional of " << notionalOverride_);
        notionalCalculation_ = "Override";
    } else {
        // Convert everything to proper case to match xml schema
        notionalCalculation_ = boost::to_lower_copy(XMLUtils::getChildValue(compNode, "NotionalCalculation"));
        notionalCalculation_[0] = toupper(notionalCalculation_[0]);
        QL_REQUIRE(notionalCalculation_ != "Override", "Notional override value has not been provided.");
    }

    if (XMLUtils::getChildNode(compNode, "PortfolioBasket")) {
        portfolioBasket_ = XMLUtils::getChildValueAsBool(node, "PortfolioBasket", false);
    } else {
        portfolioBasket_ = false;
    }

    portfolioId_ = XMLUtils::getChildValue(compNode, "BasketName", false);
    indexQuantity_ = Null<Real>();

    XMLNode* tradesNode = XMLUtils::getChildNode(compNode, "Components");
    if (portfolioBasket_ && portfolioId_.empty()) {
        QL_REQUIRE(tradesNode, "Required a Portfolio Id or a Components Node.");
    } else if (portfolioBasket_) {
        if (auto n = XMLUtils::getChildNode(compNode, "IndexQuantity")) {
            indexQuantity_ = parseReal(XMLUtils::getNodeValue(n));
        }
    }
    if ((portfolioBasket_ && portfolioId_.empty()) || (!portfolioBasket_)) {

        vector<XMLNode*> tradeNodes = XMLUtils::getChildrenNodes(tradesNode, "Trade");
        vector<XMLNode*> subTradeNodes = XMLUtils::getChildrenNodes(tradesNode, "SubTrade");
        vector<XMLNode*> nodes = vector<XMLNode*>();
        nodes.insert(nodes.end(), tradeNodes.begin(), tradeNodes.end());
        nodes.insert(nodes.end(), subTradeNodes.begin(), subTradeNodes.end());
            
        //vector<XMLNode*> nodes = XMLUtils::getChildrenNodes(tradesNode, "Trade");
        for (Size i = 0; i < nodes.size(); i++) {
            string tradeType = XMLUtils::getChildValue(nodes[i], "TradeType", false);
            string subTradeType = XMLUtils::getChildValue(nodes[i], "SubTradeType", false);
            if (tradeType.empty()) {
                if (subTradeType.empty()) {
                    std::cout << "No trade type or sub trade type found\n";
                } else {
                    tradeType = subTradeType;
                }
            }
            
            string id = XMLUtils::getAttribute(nodes[i], "id");
            if (id == "") {
                WLOG("Empty component trade id being overwritten in composite trade " << this->id() << ".");
            }
            id = this->id() + "_" + std::to_string(i);
            DLOG("Parsing composite trade " << this->id() << " node " << i << " with id: " << id);

            QuantLib::ext::shared_ptr<Trade> trade;
            try {
                trade = TradeFactory::instance().build(tradeType);
                trade->id() = id;
                trade->isSubTrade() = true;
                Envelope componentEnvelope;
                if (XMLNode* envNode = XMLUtils::getChildNode(nodes[i], "Envelope")) {
                    componentEnvelope.fromXML(envNode);
                }
                Envelope env = this->envelope();
                // the component trade's envelope is the main trade's envelope with possibly overwritten add fields
                for (auto const& [k, v] : componentEnvelope.fullAdditionalFields()) {
                    env.setAdditionalField(k, v);
                }

                trade->setEnvelope(env);
                trade->fromXML(nodes[i]);
                trades_.push_back(trade);
                DLOG("Added Trade " << id << " (" << trade->id() << ")"
                                    << " type:" << tradeType << " to composite trade " << this->id() << ".");
            } catch (const std::exception& e) {
                StructuredTradeErrorMessage(
                    id, this->tradeType(),
                    "Failed to build subtrade with id '" + id + "' inside composite trade: ", e.what())
                    .log();
            }
        }
        LOG("Finished Parsing XML doc");
    }
}

XMLNode* CompositeTrade::toXML(XMLDocument& doc) const {
    XMLNode* node = Trade::toXML(doc);
    XMLNode* compNode = doc.allocNode("CompositeTradeData");
    XMLUtils::appendNode(node, compNode);

    XMLUtils::addChild(doc, compNode, "Currency", currency_);
    if (notionalCalculation_ == "Override")
        XMLUtils::addChild(doc, compNode, "NotionalOverride", notionalOverride_);
    XMLUtils::addChild(doc, compNode, "NotionalCalculation", notionalCalculation_);

    XMLNode* tradesNode = doc.allocNode("Components");
    XMLUtils::appendNode(compNode, tradesNode);
    for (auto trade : trades_) {
        XMLNode* subTradeNode = trade->toXML(doc);
        XMLUtils::appendNode(tradesNode, subTradeNode);
    }
    return node;
}

Real CompositeTrade::calculateNotional(const vector<Real>& notionals) const {
    if (notionalCalculation_ == "Sum" || notionalCalculation_ == "")
        return std::accumulate(notionals.begin(), notionals.end(), 0.0);
    else if (notionalCalculation_ == "Mean" || notionalCalculation_ == "Average")
        return std::accumulate(notionals.begin(), notionals.end(), 0.0) / notionals.size();
    else if (notionalCalculation_ == "First")
        return notionals[0];
    else if (notionalCalculation_ == "Last")
        return notionals.back();
    else if (notionalCalculation_ == "Min")
        return *std::min_element(notionals.begin(), notionals.end());
    else if (notionalCalculation_ == "Max")
        return *std::min_element(notionals.begin(), notionals.end());
    else if (notionalCalculation_ == "Override")
        return notionalOverride_;
    else
        QL_FAIL("Unsupported notional calculation type.");
}

map<string, RequiredFixings::FixingDates> CompositeTrade::fixings(const Date& settlementDate) const {

    map<string, RequiredFixings::FixingDates> result;
    for (const auto& t : trades_) {
        auto fixings = t->fixings(settlementDate);
        for (const auto& [indexName, fixingDates] : fixings) {
            result[indexName].addDates(fixingDates);
        }
    }
    return result;
}

std::map<AssetClass, std::set<std::string>>
CompositeTrade::underlyingIndices(const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceDataManager) const {

    map<AssetClass, std::set<std::string>> result;
    populateFromReferenceData(referenceDataManager);
    for (const auto& t : trades_) {
        auto underlyings = t->underlyingIndices(referenceDataManager);
        for (const auto& kv : underlyings) {
            result[kv.first].insert(kv.second.begin(), kv.second.end());
        }
    }
    return result;
}

const std::map<std::string, QuantLib::ext::any>& CompositeTrade::additionalData() const {
    additionalData_.clear();
    Size counter = 0;
    std::map<std::string, double> indexQuantities;
    for (auto const& t : trades_) {
        for (auto const& d : t->additionalData()) {
            if (d.first.starts_with("underlying_quantity_")) {
                indexQuantities[d.first] += QuantLib::ext::any_cast<double>(d.second);
            } else {
                additionalData_[d.first + "_" + std::to_string(counter)] = d.second;
            }
        }
        ++counter;
    }
    for (auto const& [k, v] : indexQuantities) {
        additionalData_[k] = v;
    }
    return additionalData_;
}

void CompositeTrade::populateFromReferenceData(const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceData) const{

    if (!portfolioId_.empty() && referenceData != nullptr &&
        (referenceData->hasData(PortfolioBasketReferenceDatum::TYPE, portfolioId_))) {
        auto ptfRefData = QuantLib::ext::dynamic_pointer_cast<PortfolioBasketReferenceDatum>(
            referenceData->getData(PortfolioBasketReferenceDatum::TYPE, portfolioId_));
        QL_REQUIRE(ptfRefData, "could not cast to PortfolioBasketReferenceDatum, this is unexpected");
        getTradesFromReferenceData(ptfRefData);
    } else {
        DLOG("Could not get PortfolioBasketReferenceDatum for Id " << portfolioId_ << " leave data in trade unchanged");
    }
}

void CompositeTrade::getTradesFromReferenceData(
    const QuantLib::ext::shared_ptr<PortfolioBasketReferenceDatum>& ptfReferenceDatum) const{

    DLOG("populating portfolio basket data from reference data");
    QL_REQUIRE(ptfReferenceDatum, "populateFromReferenceData(): empty cbo reference datum given");

    auto refData = ptfReferenceDatum->getTrades();
    trades_.clear();
    for (Size i = 0; i < refData.size(); i++) {
        trades_.push_back(refData[i]);
    }
    LOG("Finished Parsing XML doc");
}

bool CompositeTrade::isExpired(const Date& d) const {
    for (auto const& t : trades_) {
        // if any trade is not expired, the composite is not expired
        if (!t->isExpired(d))
            return false;
    }
    // if we get here all the trades are expired and so is the composite
    return true;
}

std::vector<TradeCashflowReportData> CompositeTrade::cashflows(const std::string& baseCurrency,
    const QuantLib::ext::shared_ptr<ore::data::Market>& market,
    const std::string& configuration,
    const bool includePastCashflows) const {
    std::vector<TradeCashflowReportData> cashflows;
    for (const auto& t : trades_) {
		auto tradeCashflows = t->cashflows(baseCurrency, market, configuration, includePastCashflows);
		cashflows.insert(cashflows.end(), tradeCashflows.begin(), tradeCashflows.end());
	}
    return cashflows;
}

std::vector<TradeCashflowValue> CompositeTrade::cashflowValues(const CashflowWindow& window) const {
    std::vector<TradeCashflowValue> cashflows;
    for (const auto& trade : trades_) {
        auto tradeCashflows = trade->cashflowValues(window);
        cashflows.insert(cashflows.end(), tradeCashflows.begin(), tradeCashflows.end());
    }
    return cashflows;
}

} // namespace data
} // namespace ore
