/*
  Copyright (C) 2021 Quaternion Risk Management Ltd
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
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/instrumentparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/portfolio/barrieroptionwrapper.hpp>
#include <ored/portfolio/builders/fxbarrieroption.hpp>
#include <ored/portfolio/builders/equitybarrieroption.hpp>
#include <ored/portfolio/barrieroption.hpp>
#include <ored/utilities/indexnametranslator.hpp>

#include <boost/make_shared.hpp>
#include <ored/portfolio/builders/fxoption.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/portfolio/fxoption.hpp>
#include <ored/portfolio/structuredtradewarning.hpp>
#include <ored/utilities/indexparser.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/marketdata.hpp>
#include <ql/errors.hpp>
#include <ql/exercise.hpp>
#include <ql/instruments/barrieroption.hpp>
#include <ql/instruments/barriertype.hpp>
#include <qle/instruments/cashsettledeuropeanoption.hpp>
#include <ql/instruments/compositeinstrument.hpp>
#include <ql/instruments/vanillaoption.hpp>
#include <qle/indexes/fxindex.hpp>
#include <ql/instruments/doublebarrieroption.hpp>

using namespace QuantLib;
using namespace QuantExt;

namespace ore {
namespace data {

void BarrierOption::build(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) { 
    QL_REQUIRE(tradeActions().empty(), "TradeActions not supported for FxBarrierOption");

    checkBarriers();

    QL_REQUIRE(barrier_.levels().size() > 0 && barrier_.levels().size() <= 2, "BarrierOption must have 1 or 2 levels");
    QL_REQUIRE(option_.style() == "European", "Option Style unknown: " << option_.style());
    QL_REQUIRE(option_.exerciseDates().size() == 1, "Invalid number of exercise dates");
        
    // get the expiry date
    Date expiryDate = parseDate(option_.exerciseDates().front());
    Date payDate = expiryDate;
    const QuantLib::ext::optional<OptionPaymentData>& opd = option_.paymentData();
    if (opd) {
        if (opd->rulesBased()) {
            Calendar payCalendar = opd->calendar();
            payDate = payCalendar.advance(expiryDate, opd->lag(), Days, opd->convention());
        } else {
            if (opd->dates().size() > 1)
                ore::data::StructuredTradeWarningMessage(id(), tradeType(), "Trade build",
                                                         "Found more than 1 payment date. The first one will be used.")
                    .log();
            payDate = opd->dates().front();
        }
    }
    QL_REQUIRE(payDate >= expiryDate, "Settlement date cannot be earlier than expiry date");

    Real rebate = barrier_.rebate() / tradeMultiplier();
    QL_REQUIRE(rebate >= 0, "rebate must be non-negative");

    auto delegatingBldr = getDelegatingBuilder(engineFactory);
    if (delegatingBldr) {
        delegatingTrade_  = delegatingBldr->build(this, engineFactory);
        instrument_ = delegatingTrade_->instrument();
        maturity_ = delegatingTrade_->maturity();
        npvCurrency_ = delegatingTrade_->npvCurrency();
        additionalData_ = delegatingTrade_->additionalData();
        requiredFixings_ = delegatingTrade_->requiredFixings();
        setSensitivityTemplate(delegatingTrade_->sensitivityTemplate());
        addProductModelEngine(delegatingTrade_->productModelEngine());
        // notional and notional currency are defined in overriden methods!
        return;
    }

    // set the maturity
    maturity_ = std::max(option_.premiumData().latestPremiumDate(), payDate);
    maturityType_ = maturity_ == payDate ? "Pay Date" : "Option's Latest Premium Date";

    // fx base
    // Payoff
    Option::Type type = parseOptionType(option_.callPut());
    QuantLib::ext::shared_ptr<StrikedTypePayoff> payoff(new PlainVanillaPayoff(type, strike()));

    QuantLib::ext::shared_ptr<Exercise> exercise = QuantLib::ext::make_shared<EuropeanExercise>(expiryDate);
    // QL does not have an FXBarrierOption, so we add a barrier option and a vanilla option here and wrap
    // it in a composite to get the notional in.

    Settlement::Type settleType = parseSettlementType(option_.settlement());
    Position::Type positionType = parsePositionType(option_.longShort());

    QuantLib::ext::shared_ptr<Instrument> vanilla;
    QuantLib::ext::shared_ptr<Instrument> barrier;
    QuantLib::ext::shared_ptr<InstrumentWrapper> instWrapper;

    bool exercised = false;
    Real exercisePrice = Null<Real>();

    if (payDate > expiryDate) {
        // Has the option been marked as exercised
        const QuantLib::ext::optional<OptionExerciseData>& oed = option_.exerciseData();
        if (oed) {
            QL_REQUIRE(oed->date() == expiryDate, "The supplied exercise date ("
                                                      << io::iso_date(oed->date())
                                                      << ") should equal the option's expiry date ("
                                                      << io::iso_date(expiryDate) << ").");
            exercised = true;
            exercisePrice = oed->price();
        }

        QuantLib::ext::shared_ptr<Index> index;
        if (option_.isAutomaticExercise()) {
            index = getIndex();
            QL_REQUIRE(index, "Barrier option trade with delayed payment "
                                  << id() << ": the FXIndex node needs to be populated.");
            requiredFixings_.addFixingDate(expiryDate, index->name(), payDate);
        }
        vanilla = QuantLib::ext::make_shared<CashSettledEuropeanOption>(payoff->optionType(), payoff->strike(), expiryDate,
                                                                payDate, option_.isAutomaticExercise(), index,
                                                                exercised, exercisePrice);
    } else {
        vanilla = QuantLib::ext::make_shared<VanillaOption>(payoff, exercise);
    }
    
    boost::variant<Barrier::Type, DoubleBarrier::Type> barrierType;
    if (barrier_.levels().size() < 2) {
        barrierType = parseBarrierType(barrier_.type());
        barrier = QuantLib::ext::make_shared<QuantLib::BarrierOption>(boost::get<Barrier::Type>(barrierType), barrier_.levels()[0].value(), 
            rebate, payoff, exercise);
    } else {
        barrierType = parseDoubleBarrierType(barrier_.type());
        barrier = QuantLib::ext::make_shared<QuantLib::DoubleBarrierOption>(boost::get<DoubleBarrier::Type>(barrierType),
            barrier_.levels()[0].value(), barrier_.levels()[1].value(), rebate, payoff, exercise);
    }
    int strictBarrier = barrier_.strictComparison() ? boost::lexical_cast<int>(barrier_.strictComparison().value()) : 0;

    QuantLib::ext::shared_ptr<QuantLib::PricingEngine> barrierEngine = barrierPricingEngine(engineFactory, expiryDate, payDate);
    QuantLib::ext::shared_ptr<QuantLib::PricingEngine> vanillaEngine = vanillaPricingEngine(engineFactory, expiryDate, payDate);
   
    // set pricing engines
    barrier->setPricingEngine(barrierEngine);
    vanilla->setPricingEngine(vanillaEngine);

    QuantLib::ext::shared_ptr<QuantLib::Index> index = getIndex();
    const QuantLib::Handle<QuantLib::Quote>& spot = spotQuote();
    auto underlying = QuantLib::ext::make_shared<VanillaInstrument>(vanilla, npvCurrency_,
        envelope().additionalField("discount_curve", false));
    if (barrier_.levels().size() < 2) {
        instWrapper = QuantLib::ext::make_shared<SingleBarrierOptionWrapper>(barrier, npvCurrency_,
            envelope().additionalField("discount_curve", false), positionType == Position::Long ? true : false,
            expiryDate, payDate, settleType == Settlement::Physical ? true : false, underlying,
            boost::get<Barrier::Type>(barrierType), spot, barrier_.levels()[0].value(), rebate, tradeCurrency(),
            startDate_, index, calendar_, tradeMultiplier(), tradeMultiplier(),
            std::vector<QuantLib::ext::shared_ptr<Instrument>>{}, std::vector<Real>{}, barrier_.overrideTriggered(),
            getLowIndex(), getHighIndex(), strictBarrier);
    } else {
        instWrapper = QuantLib::ext::make_shared<DoubleBarrierOptionWrapper>(barrier, npvCurrency_,
            envelope().additionalField("discount_curve", false), positionType == Position::Long ? true : false,
            expiryDate, payDate, settleType == Settlement::Physical ? true : false, underlying,
            boost::get<DoubleBarrier::Type>(barrierType), spot, barrier_.levels()[0].value(),
            barrier_.levels()[1].value(), rebate, tradeCurrency(), startDate_, index, calendar_, tradeMultiplier(),
            tradeMultiplier(), std::vector<QuantLib::ext::shared_ptr<Instrument>>{}, std::vector<Real>{},
            barrier_.overrideTriggered(), getLowIndex(), getHighIndex(), strictBarrier);
    }
    instrument_ = instWrapper;

    Calendar fixingCal = index ? index->fixingCalendar() : calendar_;
    if (startDate_ != Null<Date>() && !indexFixingName().empty()) {
        auto lowIndex = getLowIndex();
        auto highIndex = getHighIndex();
        const std::string indexNameLows = lowIndex ? IndexNameTranslator::instance().oreName(lowIndex->name()) : "";
        const std::string indexNameHighs = highIndex ? IndexNameTranslator::instance().oreName(highIndex->name()) : "";
        for (Date d = fixingCal.adjust(startDate_); d <= expiryDate; d = fixingCal.advance(d, 1 * Days)) {
            requiredFixings_.addFixingDate(d, indexFixingName(), payDate);
            if (!indexNameLows.empty())
                requiredFixings_.addFixingDate(d, indexNameLows, payDate, false, false);
            if (!indexNameHighs.empty())
                requiredFixings_.addFixingDate(d, indexNameHighs, payDate, false, false);
        }
    }

    // Add additional premium payments
    Real bsInd = (positionType == QuantLib::Position::Long ? 1.0 : -1.0);
    string discountCurve = envelope().additionalField("discount_curve", false, std::string());
    instrument_->addPremiums(bsInd * tradeMultiplier(), option_.premiumData(), -bsInd,
                tradeCurrency(), discountCurve, engineFactory, engineFactory->configuration(MarketContext::pricing));
}

QuantLib::Real BarrierOption::notional(NotionalType type) const {
    return delegatingTrade_ != nullptr ? delegatingTrade_->notional() : Trade::notional();
}

string BarrierOption::notionalCurrency() const {
    return delegatingTrade_ != nullptr ? delegatingTrade_->notionalCurrency() : Trade::notionalCurrency();
}

void BarrierOption::fromXML(XMLNode* node) {
    Trade::fromXML(node);
    XMLNode* dataNode = XMLUtils::getChildNode(node, tradeType_ + "Data");
    QL_REQUIRE(dataNode, "No " + tradeType_ + " Node");
    option_.fromXML(XMLUtils::getChildNode(dataNode, "OptionData"));
    barrier_.fromXML(XMLUtils::getChildNode(dataNode, "BarrierData"));
    startDate_ = ore::data::parseDate(XMLUtils::getChildValue(dataNode, "StartDate", false));
    calendarStr_ = XMLUtils::getChildValue(dataNode, "Calendar", false);
    calendar_ = parseCalendar(calendarStr_);

    additionalFromXml(dataNode);
}

XMLNode* BarrierOption::toXML(XMLDocument& doc) const {
    XMLNode* node = Trade::toXML(doc);
    XMLNode* barNode = doc.allocNode(tradeType_ + "Data");
    XMLUtils::appendNode(node, barNode);

    XMLUtils::appendNode(barNode, option_.toXML(doc));
    XMLUtils::appendNode(barNode, barrier_.toXML(doc));
    if (startDate_ != Date())
        XMLUtils::addChild(doc, barNode, "StartDate", to_string(startDate_));
    if (!calendarStr_.empty())
        XMLUtils::addChild(doc, barNode, "Calendar", calendarStr_);
    additionalToXml(doc, barNode);

    return node;
}

std::string FxOptionWithBarrier::indexFixingName() {
    if (fxIndexStr_.empty())
        return boughtCurrency_ + soldCurrency_;
    else
        return fxIndexStr_;
}

QuantLib::ext::shared_ptr<DelegatingEngineBuilder>
FxOptionWithBarrier::getDelegatingBuilder(const QuantLib::ext::shared_ptr<EngineFactory>& ef) {
    QuantLib::ext::shared_ptr<FxBarrierOptionScriptedEngineBuilder> fxEuropeanBarrierOptionBuilder;
    try {
        fxEuropeanBarrierOptionBuilder =
            QuantLib::ext::dynamic_pointer_cast<FxBarrierOptionScriptedEngineBuilder>(ef->builder(tradeType()));
        DLOG("FxEuropeanBarrierOptionScriptedEngineBuilder found for trade " << tradeType_);
    } catch (...) {
        // no delegating builder found
    }
    return fxEuropeanBarrierOptionBuilder;
}

void FxOptionWithBarrier::build(const QuantLib::ext::shared_ptr<ore::data::EngineFactory>& ef) { 

    // ISDA taxonomy
    additionalData_["isdaAssetClass"] = string("Foreign Exchange");
    additionalData_["isdaBaseProduct"] = string("Simple Exotic");
    additionalData_["isdaSubProduct"] = string("Barrier");    
    additionalData_["isdaTransaction"] = string("");  
    
    additionalData_["boughAmount"] = boughtAmount_;
    additionalData_["boughtCurrency"] = boughtCurrency_;
    additionalData_["soldAmount"] = soldAmount_;
    additionalData_["soldCurrency"] = soldCurrency_;

    npvCurrency_ = soldCurrency_; // sold is the domestic
    notional_ = soldAmount_;
    notionalCurrency_ = soldCurrency_; // sold is the domestic

    QuantLib::Date expiryDate = parseDate(option().exerciseDates().front());
    maturity_ = std::max(option().premiumData().latestPremiumDate(), expiryDate);
    maturityType_ = maturity_ == expiryDate ? "Expiry Date" : "Option's Latest Premium Date";

    spotQuote_ = ef->market()->fxSpot(boughtCurrency_ + soldCurrency_);
    fxIndex_ = ef->market()->fxIndex(indexFixingName(), ef->configuration(MarketContext::pricing)).currentLink();
    DLOG("Trying to get index name for daily lows: " << fxIndex_->name());
    std::string indexNameDailyLows =
        !fxIndexDailyLowsStr_.empty() ? fxIndexDailyLowsStr_ : fxIndexNameForDailyLows(fxIndex_);
    DLOG("Got index name for daily lows: " << indexNameDailyLows);
    if (!indexNameDailyLows.empty()) {
        fxIndexLows_ =
            ef->market()->fxIndex(indexNameDailyLows, ef->configuration(MarketContext::pricing)).currentLink();
    }

    std::string indexNameDailyHighs = 
        !fxIndexDailyHighsStr_.empty() ? fxIndexDailyHighsStr_ : fxIndexNameForDailyHighs(fxIndex_);
    if (!indexNameDailyHighs.empty()) {
        fxIndexHighs_ =
            ef->market()->fxIndex(indexNameDailyHighs, ef->configuration(MarketContext::pricing)).currentLink();
    }

    BarrierOption::build(ef);
}

void FxOptionWithBarrier::additionalFromXml(XMLNode* node) {
    fxIndexStr_ = XMLUtils::getChildValue(node, "FXIndex", false);
    fxIndexDailyLowsStr_ = XMLUtils::getChildValue(node, "FXIndexDailyLows", false);
    fxIndexDailyHighsStr_ = XMLUtils::getChildValue(node, "FXIndexDailyHighs", false);
    boughtCurrency_ = XMLUtils::getChildValue(node, "BoughtCurrency", true);
    soldCurrency_ = XMLUtils::getChildValue(node, "SoldCurrency", true);
    boughtAmount_ = XMLUtils::getChildValueAsDouble(node, "BoughtAmount", true);
    soldAmount_ = XMLUtils::getChildValueAsDouble(node, "SoldAmount", true);
}

void FxOptionWithBarrier::additionalToXml(XMLDocument& doc, XMLNode* node) const {
    if (!fxIndexStr_.empty())
        XMLUtils::addChild(doc, node, "FXIndex", fxIndexStr_);
    if (!fxIndexDailyLowsStr_.empty())
        XMLUtils::addChild(doc, node, "FXIndexDailyLows", fxIndexDailyLowsStr_);
    if (!fxIndexDailyHighsStr_.empty())
        XMLUtils::addChild(doc, node, "FXIndexDailyHighs", fxIndexDailyHighsStr_);
    XMLUtils::addChild(doc, node, "BoughtCurrency", boughtCurrency_);
    XMLUtils::addChild(doc, node, "BoughtAmount", boughtAmount_);
    XMLUtils::addChild(doc, node, "SoldCurrency", soldCurrency_);
    XMLUtils::addChild(doc, node, "SoldAmount", soldAmount_);
}


void EquityOptionWithBarrier::build(const QuantLib::ext::shared_ptr<ore::data::EngineFactory>& ef) {

    additionalData_["isdaAssetClass"] = string("Equity");
    additionalData_["isdaBaseProduct"] = string("Option");
    additionalData_["isdaSubProduct"] = string("Price Return Basic Performance");  
    additionalData_["isdaTransaction"] = string("");  

    additionalData_["quantity"] = quantity_;
    additionalData_["strike"] = tradeStrike_.value();
    additionalData_["strikeCurrency"] = tradeStrike_.currency();

    QuantLib::Date expiryDate = parseDate(option().exerciseDates().front());
    maturity_ = std::max(option().premiumData().latestPremiumDate(), expiryDate);
    maturityType_ = maturity_ == expiryDate ? "Expiry Date" : "Option's Latest Premium Date";

    if (tradeStrike_.currency().empty())
        tradeStrike_.setCurrency(currencyStr_);

    npvCurrency_ = currency_.code();

    // Notional - we really need todays spot to get the correct notional.
    // But rather than having it move around we use strike * quantity
    notional_ = tradeStrike_.value() * quantity_;
    notionalCurrency_ = CurrencyParser::instance().parseCurrencyWithMinors(tradeStrike_.currency()).code();

    eqIndex_ = ef->market()->equityCurve(equityName()).currentLink();

    BarrierOption::build(ef);
}

map<AssetClass, set<string>> EquityOptionWithBarrier::underlyingIndices(
    const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceDataManager) const {
    return {{AssetClass::EQ, set<string>({equityName()})}};
}

void EquityOptionWithBarrier::additionalFromXml(XMLNode* node) {
    XMLNode* tmp = XMLUtils::getChildNode(node, "Underlying");
    if (!tmp)
        tmp = XMLUtils::getChildNode(node, "Name");
    equityUnderlying_.fromXML(tmp);
    currencyStr_ = XMLUtils::getChildValue(node, "Currency", true);
    currency_ = CurrencyParser::instance().parseCurrencyWithMinors(currencyStr_);
    tradeStrike_.fromXML(node);
    quantity_ = XMLUtils::getChildValueAsDouble(node, "Quantity", true);
}

void EquityOptionWithBarrier::additionalToXml(XMLDocument& doc, XMLNode* node) const {
    XMLUtils::appendNode(node, equityUnderlying_.toXML(doc));
    XMLUtils::appendNode(node, tradeStrike_.toXML(doc));
    XMLUtils::addChild(doc, node, "Currency", currencyStr_);
    XMLUtils::addChild(doc, node, "Quantity", quantity_);
}

QuantLib::ext::shared_ptr<DelegatingEngineBuilder>
EquityOptionWithBarrier::getDelegatingBuilder(const QuantLib::ext::shared_ptr<EngineFactory>& ef) {
    QuantLib::ext::shared_ptr<EquityBarrierOptionScriptedEngineBuilder> equityBarrierOptionBuilder;
    try {
        equityBarrierOptionBuilder =
            QuantLib::ext::dynamic_pointer_cast<EquityBarrierOptionScriptedEngineBuilder>(ef->builder(tradeType()));
        DLOG("EquityBarrierOptionScriptedEngineBuilder found for trade " << tradeType_);
    } catch (...) {
        // no delegating builder found
    }
    return equityBarrierOptionBuilder;
}

} // namespace data
} // namespace oreplus
