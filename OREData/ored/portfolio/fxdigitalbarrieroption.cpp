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

#include <ored/utilities/currencyparser.hpp>
#include <boost/make_shared.hpp>
#include <ored/portfolio/builders/fxoption.hpp>
#include <ored/portfolio/builders/fxdigitalbarrieroption.hpp>
#include <ored/portfolio/builders/fxdigitaloption.hpp>
#include <ored/portfolio/barrieroptionwrapper.hpp>
#include <ored/portfolio/fxdigitalbarrieroption.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/utilities/indexparser.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/instrumentparsers.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/marketdata.hpp>
#include <ql/errors.hpp>
#include <ql/exercise.hpp>
#include <ql/instruments/barrieroption.hpp>
#include <ql/instruments/compositeinstrument.hpp>
#include <ql/instruments/vanillaoption.hpp>
#include <qle/indexes/fxindex.hpp>
#include <qle/instruments/cashsettledeuropeanoption.hpp>

using namespace QuantLib;

namespace ore {
namespace data {

void FxDigitalBarrierOption::build(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {

    // ISDA taxonomy
    additionalData_["isdaAssetClass"] = string("Foreign Exchange");
    additionalData_["isdaBaseProduct"] = string("Simple Exotic");
    additionalData_["isdaSubProduct"] = string("Digital");  
    additionalData_["isdaTransaction"] = string("");

    const QuantLib::ext::shared_ptr<Market> market = engineFactory->market();

    // Only American supported for now
    QL_REQUIRE(tradeActions().empty(), "TradeActions not supported for FxOption");
    QL_REQUIRE(option_.style() == "European", "Option Style unknown: " << option_.style());
    QL_REQUIRE(option_.exerciseDates().size() == 1, "Invalid number of exercise dates");
    QL_REQUIRE(strike_ > 0.0 && strike_ != Null<Real>(), "Invalid strike " << strike_);
    if (auto scriptedBuilder = QuantLib::ext::dynamic_pointer_cast<FxDigitalBarrierOptionScriptedEngineBuilder>(
            engineFactory->builder(tradeType_))) {
        auto delegatedTrade = scriptedBuilder->build(this, engineFactory);
        instrument_ = delegatedTrade->instrument();
        maturity_ = delegatedTrade->maturity();
        npvCurrency_ = delegatedTrade->npvCurrency();
        additionalData_ = delegatedTrade->additionalData();
        requiredFixings_ = delegatedTrade->requiredFixings();
        setSensitivityTemplate(delegatedTrade->sensitivityTemplate());
        addProductModelEngine(delegatedTrade->productModelEngine());
        return;
    }

    Currency boughtCcy = parseCurrency(foreignCurrency_);
    Currency soldCcy = parseCurrency(domesticCurrency_);
    Real level = barrier_.levels()[0].value();
    Date start = ore::data::parseDate(startDate_);
    Real rebate = barrier_.rebate();
    int strictBarrier = barrier_.strictComparison() ? boost::lexical_cast<int>(barrier_.strictComparison().value()) : 0;

    QL_REQUIRE(rebate >= 0, "rebate must be non-negative");

    QL_REQUIRE(level > 0.0 && level != Null<Real>(), "Invalid level " << level);

    // Payoff and Barrier Type
    QL_REQUIRE(barrier_.style().empty() || barrier_.style() == "American", "Only american barrier style suppported");
    Option::Type type = parseOptionType(option_.callPut());
    Barrier::Type barrierType = parseBarrierType(barrier_.type());

    // Handle PayoffCurrency, we might have to flip the trade here
    Real strike = strike_;
    bool flipResults = false;
    if (payoffCurrency_ == "") {
        DLOG("PayoffCurrency defaulting to " << domesticCurrency_ << " for FxDigitalBarrierOption " << id());
    } else if (payoffCurrency_ == foreignCurrency_) {
        // Invert the trade, switch dom and for and flip Put/Call
        strike = 1.0 / strike;
        level = 1.0 / level;
        std::swap(boughtCcy, soldCcy);
        type = type == Option::Call ? Option::Put : Option::Call;
        switch (barrierType) {
        case Barrier::DownIn:
            barrierType = Barrier::UpIn;
            break;
        case Barrier::UpIn:
            barrierType = Barrier::DownIn;
            break;
        case Barrier::DownOut:
            barrierType = Barrier::UpOut;
            break;
        case Barrier::UpOut:
            barrierType = Barrier::DownOut;
            break;
        }
        flipResults = true;
    } else if (payoffCurrency_ != domesticCurrency_) {
        QL_FAIL("Invalid Payoff currency (" << payoffCurrency_ << ") for FxDigitalBarrierOption " << foreignCurrency_
                                            << domesticCurrency_);
    }
    DLOG("Setting up FxDigitalBarrierOption with strike " << strike << " level " << level << " foreign/bought "
                                                          << boughtCcy << " domestic/sold " << soldCcy);

    // from this point on it's important not to use domesticCurrency_, foreignCurrency_, strike_, barrier_.level(), etc
    // rather the local variables (boughtCcy, soldCcy, strike, level, etc) should be used as they may have been flipped.

    additionalData_["payoffAmount"] = payoffAmount_;
    additionalData_["payoffCurrency"] = payoffCurrency_;
    additionalData_["effectiveForeignCurrency"] = boughtCcy.code();
    additionalData_["effectiveDomesticCurrency"] = soldCcy.code();

    npvCurrency_ = soldCcy.code(); // sold is the domestic
    notional_ = payoffAmount_;
    notionalCurrency_ = payoffCurrency_ != "" ? payoffCurrency_ : domesticCurrency_; // see logic above
    
    // Exercise
    // Digital Barrier Options assume an American exercise that pays at expiry
    Date expiryDate = parseDate(option_.exerciseDates().front());
    QuantLib::ext::shared_ptr<Exercise> exercise = QuantLib::ext::make_shared<EuropeanExercise>(expiryDate);
    maturity_ = std::max(option_.premiumData().latestPremiumDate(), expiryDate);
    maturityType_ = maturity_ == expiryDate ? "Expiry Date" : "Option's Latest Premium Date";

    // Create a CashOrNothing payoff for digital options
    QuantLib::ext::shared_ptr<StrikedTypePayoff> payoff =
        QuantLib::ext::make_shared<CashOrNothingPayoff>(type, strike, payoffAmount_);

    // QL does not have an FXDigitalBarrierOption, so we add a barrier option here and wrap
    // it in a composite. If an 'in' barrier is triggered the trade becomes an FxDigitalOption, so the underlying
    // digital leg is set up as a CashSettledEuropeanOption (paying at expiry) so that the FxDigitalOption engine,
    // which requires a payment date in its arguments, can price it.
    QuantLib::ext::shared_ptr<Instrument> vanilla = QuantLib::ext::make_shared<QuantExt::CashSettledEuropeanOption>(
        type, strike, payoffAmount_, expiryDate, expiryDate, false, nullptr, false, Null<Real>());
    QuantLib::ext::shared_ptr<Instrument> barrier =
        QuantLib::ext::make_shared<BarrierOption>(barrierType, level, rebate, payoff, exercise);

    // Check if the barrier has been triggered already
    Calendar cal = ore::data::parseCalendar(calendar_);
    QuantLib::ext::shared_ptr<QuantExt::FxIndex> fxIndex, fxIndexLows, fxIndexHighs;
    std::string indexNameDailyLows, indexNameDailyHighs;
    if (!fxIndex_.empty()) {
        fxIndex = buildFxIndex(fxIndex_, soldCcy.code(), boughtCcy.code(), engineFactory->market(),
                               engineFactory->configuration(MarketContext::pricing));
        indexNameDailyLows = !fxIndexDailyLowsStr_.empty() ? fxIndexDailyLowsStr_ : fxIndexNameForDailyLows(fxIndex);
        DLOG("Got index name for daily lows: " << indexNameDailyLows << " and explicit index " << fxIndexDailyLowsStr_);
        if (!indexNameDailyLows.empty()) {
            fxIndexLows = buildFxIndex(indexNameDailyLows, soldCcy.code(), boughtCcy.code(), engineFactory->market(),
                                       engineFactory->configuration(MarketContext::pricing));
        }

        indexNameDailyHighs =
            !fxIndexDailyHighsStr_.empty() ? fxIndexDailyHighsStr_ : fxIndexNameForDailyHighs(fxIndex);
            DLOG("Got index name for daily highs: " << indexNameDailyHighs << " and explicit index " << fxIndexDailyHighsStr_);
        if (!indexNameDailyHighs.empty()) {
            fxIndexHighs = buildFxIndex(indexNameDailyHighs, soldCcy.code(), boughtCcy.code(), engineFactory->market(),
                                        engineFactory->configuration(MarketContext::pricing));
        }
    }

    // set pricing engines
    // we buy foreign with domestic(=sold ccy).
    QuantLib::ext::shared_ptr<EngineBuilder> builder = engineFactory->builder(tradeType_);
    QL_REQUIRE(builder, "No builder found for " << tradeType_);
    QuantLib::ext::shared_ptr<FxDigitalBarrierOptionEngineBuilder> fxBarrierOptBuilder =
        QuantLib::ext::dynamic_pointer_cast<FxDigitalBarrierOptionEngineBuilder>(builder);
    // if an 'in' option is triggered it becomes an FxDigitalOption, so we need an fxDigitalOption pricer
    builder = engineFactory->builder("FxDigitalOption");
    QL_REQUIRE(builder, "No builder found for FxDigitalOption");
    QuantLib::ext::shared_ptr<FxDigitalOptionEngineBuilderBase> fxOptBuilder =
        QuantLib::ext::dynamic_pointer_cast<FxDigitalOptionEngineBuilderBase>(builder);
    setSensitivityTemplate(*builder);
    addProductModelEngine(*builder);

    barrier->setPricingEngine(fxBarrierOptBuilder->engine(boughtCcy, soldCcy, expiryDate));
    vanilla->setPricingEngine(fxOptBuilder->engine(boughtCcy, soldCcy, flipResults));

    Position::Type positionType = parsePositionType(option_.longShort());
    Real bsInd = (positionType == QuantLib::Position::Long ? 1.0 : -1.0);

    // If premium data is provided
    // 1) build the fee trade and pass it to the instrument wrapper for pricing
    // 2) add fee payment as additional trade leg for cash flow reporting
    string discountCurve = envelope().additionalField("discount_curve", false, std::string());
    Settlement::Type settleType = parseSettlementType(option_.settlement());

    Handle<Quote> spot = market->fxSpot(boughtCcy.code() + soldCcy.code());
    instrument_ = QuantLib::ext::make_shared<SingleBarrierOptionWrapper>(barrier, npvCurrency_,
        envelope().additionalField("discount_curve", false), positionType == Position::Long ? true : false, expiryDate,
        expiryDate, settleType == Settlement::Physical ? true : false,
        QuantLib::ext::make_shared<VanillaInstrument>(vanilla, npvCurrency_,
            envelope().additionalField("discount_curve", false)),
        barrierType, spot, level, rebate, soldCcy, start, fxIndex, cal, 1, 1,
        std::vector<QuantLib::ext::shared_ptr<Instrument>>{}, std::vector<Real>{}, barrier_.overrideTriggered(),
        fxIndexLows, fxIndexHighs, strictBarrier);
    instrument_->addPremiums(positionType == Position::Long ? 1.0 : -1.0, option_.premiumData(), -bsInd, soldCcy,
                             discountCurve, engineFactory, fxOptBuilder->configuration(MarketContext::pricing));

    if (start != Date()) {
        for (Date d = start; d <= expiryDate; d = cal.advance(d, 1 * Days)) {
            requiredFixings_.addFixingDate(d, fxIndex_, expiryDate);
            if (!indexNameDailyLows.empty())
                requiredFixings_.addFixingDate(d, indexNameDailyLows, expiryDate, false, false);
            if (!indexNameDailyHighs.empty())
                requiredFixings_.addFixingDate(d, indexNameDailyHighs, expiryDate, false, false);
        }
    }
}

void FxDigitalBarrierOption::fromXML(XMLNode* node) {
    Trade::fromXML(node);
    XMLNode* fxNode = XMLUtils::getChildNode(node, "FxDigitalBarrierOptionData");
    QL_REQUIRE(fxNode, "No FxDigitalBarrierOptionData Node");
    option_.fromXML(XMLUtils::getChildNode(fxNode, "OptionData"));
    barrier_.fromXML(XMLUtils::getChildNode(fxNode, "BarrierData"));
    startDate_ = XMLUtils::getChildValue(fxNode, "StartDate", false);
    calendar_ = XMLUtils::getChildValue(fxNode, "Calendar", false);
    fxIndex_ = XMLUtils::getChildValue(fxNode, "FXIndex", false);
    strike_ = XMLUtils::getChildValueAsDouble(fxNode, "Strike", true);
    payoffAmount_ = XMLUtils::getChildValueAsDouble(fxNode, "PayoffAmount", true);
    payoffCurrency_ = XMLUtils::getChildValue(fxNode, "PayoffCurrency", false); // optional
    foreignCurrency_ = XMLUtils::getChildValue(fxNode, "ForeignCurrency", true);
    domesticCurrency_ = XMLUtils::getChildValue(fxNode, "DomesticCurrency", true);
    fxIndexDailyLowsStr_ = XMLUtils::getChildValue(fxNode, "FXIndexDailyLows", false);
    fxIndexDailyHighsStr_ = XMLUtils::getChildValue(fxNode, "FXIndexDailyHighs", false);
}

XMLNode* FxDigitalBarrierOption::toXML(XMLDocument& doc) const {
    XMLNode* node = Trade::toXML(doc);
    XMLNode* fxNode = doc.allocNode("FxDigitalBarrierOptionData");
    XMLUtils::appendNode(node, fxNode);

    XMLUtils::appendNode(fxNode, option_.toXML(doc));
    XMLUtils::appendNode(fxNode, barrier_.toXML(doc));
    if (startDate_ != "")
        XMLUtils::addChild(doc, fxNode, "StartDate", startDate_);
    if (calendar_ != "")
        XMLUtils::addChild(doc, fxNode, "Calendar", calendar_);
    if (fxIndex_ != "")
        XMLUtils::addChild(doc, fxNode, "FXIndex", fxIndex_);
    if (!fxIndexDailyLowsStr_.empty())
        XMLUtils::addChild(doc, fxNode, "FXIndexDailyLows", fxIndexDailyLowsStr_);
    if (!fxIndexDailyHighsStr_.empty())
        XMLUtils::addChild(doc, fxNode, "FXIndexDailyHighs", fxIndexDailyHighsStr_);
    XMLUtils::addChild(doc, fxNode, "Strike", strike_);
    XMLUtils::addChild(doc, fxNode, "PayoffAmount", payoffAmount_);
    if (payoffCurrency_ != "")
        XMLUtils::addChild(doc, fxNode, "PayoffCurrency", payoffCurrency_);
    XMLUtils::addChild(doc, fxNode, "ForeignCurrency", foreignCurrency_);
    XMLUtils::addChild(doc, fxNode, "DomesticCurrency", domesticCurrency_);
    return node;
}

} // namespace data
} // namespace oreplus
