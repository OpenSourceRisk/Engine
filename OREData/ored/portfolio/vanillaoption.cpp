/*
 Copyright (C) 2018 Quaternion Risk Management Ltd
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

/*! \file ored/portfolio/vanillaoption.hpp
\brief vanilla option representation
\ingroup tradedata
*/

#include <ored/utilities/currencyparser.hpp>
#include <ored/portfolio/builders/vanillaoption.hpp>
#include <ored/portfolio/builders/quantovanillaoption.hpp>
#include <ored/portfolio/optionwrapper.hpp>
#include <ored/portfolio/vanillaoption.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/instrumentparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ql/instruments/vanillaoption.hpp>
#include <ql/instruments/quantovanillaoption.hpp>
#include <qle/instruments/vanillaforwardoption.hpp>
#include <qle/instruments/cashsettledeuropeanoption.hpp>
#include <qle/instruments/cashsettledamericanoption.hpp>
#include <qle/instruments/cashflowresults.hpp>

using namespace QuantLib;
using QuantExt::CashSettledEuropeanOption;

namespace ore {
namespace data {

namespace {

class CashSettlementExerciseValue : public Instrument {
public:
    explicit CashSettlementExerciseValue(const ext::shared_ptr<Instrument>& settlementInstrument)
        : settlementInstrument_(settlementInstrument) {
        registerWith(settlementInstrument_);
    }

    bool isExpired() const override { return false; }

protected:
    void performCalculations() const override {
        settlementInstrument_->recalculate();
        NPV_ = settlementInstrument_->NPV();
        additionalResults_ = settlementInstrument_->additionalResults();
        auto cashflows = additionalResults_.find("cashFlowResults");
        bool hasCashflowResult = false;
        if (cashflows != additionalResults_.end()) {
            const auto& results =
                ext::any_cast<const std::vector<QuantExt::CashFlowResults>&>(cashflows->second);
            if (!results.empty()) {
                NPV_ = results.front().amount;
                hasCashflowResult = true;
            }
        }
        if (!hasCashflowResult && close(NPV_, 0.0)) {
            WLOG("CashSettlementExerciseValue: settlement instrument returned zero NPV without an exercise "
                 "cashflow result.");
        }
    }

private:
    ext::shared_ptr<Instrument> settlementInstrument_;
};

} // namespace

void VanillaOptionTrade::build(const QuantLib::ext::shared_ptr<ore::data::EngineFactory>& engineFactory) {
    setNotionalAndCurrencies();

    QL_REQUIRE(tradeActions().empty(), "TradeActions not supported for VanillaOption");

    // If underlying currency is empty, then set to payment currency by default.
    // If non-empty, then check if the currencies are different for a Quanto payoff
    Currency ccy = CurrencyParser::instance().parseCurrencyWithMinors(currency_);
    Currency underlyingCurrency = underlyingCurrency_.empty() ? ccy : underlyingCurrency_;
    bool sameCcy = underlyingCurrency == ccy;
    
    if (strike_.currency().empty())
        strike_.setCurrency(ccy.code());

    // Exercise
    auto [exerciseType, exercise] = exerciseDetails();

    // Payoff
    auto [type, payoff] = payoffDetails();

    // Potentially override maturity_ and maturityType_ set in exerciseDetails() above.
    if (paymentDate_ != Null<Date>()) {
        if(tradeType_!="FxOption"){
            maturity_ = paymentDate_;
        }
        maturityType_ = "Payment Date";
    }

    // Create the instrument and then populate the name for the engine builder.
    QuantLib::ext::shared_ptr<Instrument> vanilla;
    string tradeTypeBuilder = tradeType_;
    Settlement::Type settlementType = parseSettlementType(option_.settlement());

    // For Quanto, check for Cash, except for an FX underlying
    if (!sameCcy) {
        if (settlementType == Settlement::Type::Physical) {
            QL_REQUIRE(assetClassUnderlying_ == AssetClass::FX,
                       "Physically settled Quanto options are allowed only for an FX underlying.");
        }
    }
   
    string configuration = Market::defaultConfiguration;
    string discountCurve = envelope().additionalField("discount_curve", false, std::string());

    Currency npvCurrency = CurrencyParser::instance().parseCurrencyWithMinors(npvCurrency_);
    std::optional<Currency> cashSettlementCurrency;
    Date cashSettlementPaymentDate;
    QuantLib::ext::shared_ptr<Instrument> cashSettlementExerciseInstrument;
    string cashSettlementExerciseTradeType;

    if (exerciseType == Exercise::European && settlementType == Settlement::Cash) {
        // We have a European cash settled option.

        // Get the payment date.
        const QuantLib::ext::optional<OptionPaymentData>& opd = option_.paymentData();
        Date paymentDate = expiryDate_;
        if (opd) {
            if (opd->rulesBased()) {
                const Calendar& cal = opd->calendar();
                QL_REQUIRE(cal != Calendar(), "Need a non-empty calendar for rules based payment date.");
                paymentDate = cal.advance(expiryDate_, opd->lag(), Days, opd->convention());
            } else {
                const vector<Date>& dates = opd->dates();
                QL_REQUIRE(dates.size() == 1, "Need exactly one payment date for cash settled European option.");
                paymentDate = dates[0];
            }
            QL_REQUIRE(paymentDate >= expiryDate_, "Payment date must be greater than or equal to expiry date.");
        }
        cashSettlementPaymentDate = paymentDate;
        cashSettlementExerciseTradeType = tradeType_ + "EuropeanCS";

        QuantLib::ext::shared_ptr<QuantExt::FxIndex> fxIndex;
        std::optional<Date> cashSettlementFixingDate;
        
        if (npvCurrency != ccy) {
            // If the cash settlement currency is different from the option currency, we need to build a cash settlement
            // FX index.
            auto fxIndexStr = option_.cashSettlementFxIndex();
            QL_REQUIRE(!fxIndexStr.empty(), "Cash settlement FX index must be provided when cash settlement currency is "
                                               "different from the option currency. Trade: " << id() << ".");
            fxIndex = parseFxIndex(fxIndexStr);
            fxIndex =
                buildFxIndex(option_.cashSettlementFxIndex(), npvCurrency_, ccy.code(),
                             engineFactory->market(), configuration);
            
            if (!option_.cashSettlementFixingDate().empty()) {
                cashSettlementFixingDate = parseDate(option_.cashSettlementFixingDate());
            }
            Date fixingDate = cashSettlementFixingDate.has_value() ? cashSettlementFixingDate.value()
                                                                   : fxIndex->fixingDate(paymentDate);

            Date adjustedFixingDate = fxIndex->fixingCalendar().adjust(fixingDate, Preceding);
            requiredFixings_.addFixingDate(adjustedFixingDate, fxIndexStr);

            DLOG("FX index fixing for cash settlement in " << fxIndex->name() << " with fixing date "
                 << io::iso_date(fixingDate) << " added to required fixings for trade " << id());
            // if no specific discount curve is provided, use the default discount curve for the cash settlement currency

            cashSettlementCurrency = npvCurrency;
        }
        const QuantLib::ext::optional<OptionExerciseData>& oed = option_.exerciseData();
        bool exercised = false;
        Real exercisePrice = Null<Real>();
        if (oed) {
            QL_REQUIRE(oed->date() == expiryDate_, "The supplied exercise date ("
                                                       << io::iso_date(oed->date())
                                                       << ") should equal the option's expiry date ("
                                                       << io::iso_date(expiryDate_) << ").");
            exercised = true;
            exercisePrice = oed->price();
        }

        if (option_.isAutomaticExercise()) {
            QL_REQUIRE(index_, "Option trade " << id() << " has automatic exercise so we need a valid index.");
            string indexName = indexName_;
            if (indexName.empty()) {
                indexName = index_->name();
                if (assetClassUnderlying_ == AssetClass::EQ)
                    indexName = "EQ-" + indexName;
            }
            requiredFixings_.addFixingDate(expiryDate_, indexName, paymentDate);
        }

        const bool useCashSettledInstrument =
            paymentDate > expiryDate_ || ((npvCurrency != ccy) && sameCcy);
        if (useCashSettledInstrument || engineFactory->engineData()->hasProduct(cashSettlementExerciseTradeType)) {
            cashSettlementExerciseInstrument = QuantLib::ext::make_shared<CashSettledEuropeanOption>(
                type, strike_.value(), expiryDate_, paymentDate, option_.isAutomaticExercise(), index_, exercised,
                exercisePrice, fxIndex, cashSettlementFixingDate);
        }

        // Use cash settlement option if the payment date is after the expiry date or if the cash settlement
        if (useCashSettledInstrument) {
            QL_REQUIRE(sameCcy, "Payment date must equal expiry date for a Quanto payoff. Trade: " << id() << ".");

            LOG("Build CashSettledEuropeanOption for trade " << id());
            vanilla = cashSettlementExerciseInstrument;

            // Allow for a separate pricing engine that takes care of payment on a date after expiry. Do this by
            // appending 'EuropeanCS' to the trade type.
            tradeTypeBuilder = cashSettlementExerciseTradeType;

            // Update the maturity date.
            maturity_ = paymentDate;
            maturityType_ = "Payment Date";

        } else {
            if (forwardDate_ == QuantLib::Date()) {
                if (sameCcy) {
                    LOG("Build VanillaOption for trade " << id());
                    vanilla = QuantLib::ext::make_shared<QuantLib::VanillaOption>(payoff, exercise);
                }
                else {
                    LOG("Build QuantoVanillaOption for trade " << id());
                    vanilla = QuantLib::ext::make_shared<QuantLib::QuantoVanillaOption>(payoff, exercise);
                    if (assetClassUnderlying_ == AssetClass::EQ)
                        tradeTypeBuilder = "QuantoEquityOption";
                    else if (assetClassUnderlying_ == AssetClass::COM)
                        tradeTypeBuilder = "QuantoCommodityOption";
                    else
                        QL_FAIL("Option Quanto payoff not supported for " << assetClassUnderlying_ << " class.");
                }
            } else {
                LOG("Build VanillaForwardOption for trade " << id());
                QL_REQUIRE(sameCcy, "Quanto payoff is not currently supported for Forward Options: Trade " << id());
                vanilla = QuantLib::ext::make_shared<QuantExt::VanillaForwardOption>(payoff, exercise, forwardDate_);
                if (assetClassUnderlying_ == AssetClass::COM || assetClassUnderlying_ == AssetClass::FX)
                    tradeTypeBuilder = tradeType_ + "Forward";
            }
        }
    } else if (exerciseType == Exercise::American && settlementType == Settlement::Cash) {
        // American cash settled option.

        // Get the payment date.
        const QuantLib::ext::optional<OptionPaymentData>& opd = option_.paymentData();
        Date paymentDate = expiryDate_;
        if (opd) {
            if (opd->rulesBased()) {
                const Calendar& cal = opd->calendar();
                QL_REQUIRE(cal != Calendar(), "Need a non-empty calendar for rules based payment date.");
                paymentDate = cal.advance(expiryDate_, opd->lag(), Days, opd->convention());
            } else {
                const vector<Date>& dates = opd->dates();
                QL_REQUIRE(dates.size() == 1, "Need exactly one payment date for cash settled European option.");
                paymentDate = dates[0];
            }
            QL_REQUIRE(paymentDate >= expiryDate_, "Payment date must be greater than or equal to expiry date.");
        }
        cashSettlementPaymentDate = paymentDate;
        cashSettlementExerciseTradeType = tradeType_ + "AmericanCS";

        QuantLib::ext::shared_ptr<QuantExt::FxIndex> fxIndex;
        std::optional<Date> cashSettlementFixingDate;

        if (npvCurrency != ccy) {
            // If the cash settlement currency is different from the option currency, we need to build a cash settlement
            // FX index.
            auto fxIndexStr = option_.cashSettlementFxIndex();
            QL_REQUIRE(!fxIndexStr.empty(),
                       "Cash settlement FX index must be provided when cash settlement currency is "
                       "different from the option currency. Trade: "
                           << id() << ".");
            fxIndex = parseFxIndex(fxIndexStr);
            fxIndex = buildFxIndex(option_.cashSettlementFxIndex(), npvCurrency_, ccy.code(), engineFactory->market(),
                                   configuration);

            if (!option_.cashSettlementFixingDate().empty()) {
                cashSettlementFixingDate = parseDate(option_.cashSettlementFixingDate());
            }
            Date fixingDate = cashSettlementFixingDate.has_value() ? cashSettlementFixingDate.value()
                                                                   : fxIndex->fixingDate(paymentDate);

            Date adjustedFixingDate = fxIndex->fixingCalendar().adjust(fixingDate, Preceding);
            requiredFixings_.addFixingDate(adjustedFixingDate, fxIndexStr);

            DLOG("FX index fixing for cash settlement in " << fxIndex->name() << " with fixing date "
                                                           << io::iso_date(fixingDate)
                                                           << " added to required fixings for trade " << id());
            // if no specific discount curve is provided, use the default discount curve for the cash settlement
            // currency

            cashSettlementCurrency = npvCurrency;
        }

        const QuantLib::ext::optional<OptionExerciseData>& oed = option_.exerciseData();
        bool exercised = false;
        Real exercisePrice = Null<Real>();
        if (oed) {
            QL_REQUIRE(oed->date() == expiryDate_, "The supplied exercise date ("
                                                       << io::iso_date(oed->date())
                                                       << ") should equal the option's expiry date ("
                                                       << io::iso_date(expiryDate_) << ").");
            exercised = true;
            exercisePrice = oed->price();
        }

        if (option_.isAutomaticExercise()) {
            QL_REQUIRE(index_, "Option trade " << id() << " has automatic exercise so we need a valid index.");
            string indexName = indexName_;
            if (indexName.empty()) {
                indexName = index_->name();
                if (assetClassUnderlying_ == AssetClass::EQ)
                    indexName = "EQ-" + indexName;
            }
            requiredFixings_.addFixingDate(expiryDate_, indexName, paymentDate);
        }

        const bool useCashSettledInstrument =
            paymentDate > expiryDate_ || ((npvCurrency != ccy) && sameCcy);
        if (useCashSettledInstrument || engineFactory->engineData()->hasProduct(cashSettlementExerciseTradeType)) {
            cashSettlementExerciseInstrument = QuantLib::ext::make_shared<QuantExt::CashSettledAmericanOption>(
                type, strike_.value(), expiryDate_, paymentDate, option_.isAutomaticExercise(), index_, exercised,
                exercisePrice, fxIndex, cashSettlementFixingDate);
        }

        // Use cash settlement option if the payment date is after the expiry date or if the cash settlement
        if (useCashSettledInstrument) {
            QL_REQUIRE(sameCcy, "Payment date must equal expiry date for a Quanto payoff. Trade: " << id() << ".");

            LOG("Build CashSettledAmericanOption for trade " << id());
            vanilla = cashSettlementExerciseInstrument;

            // Allow for a separate pricing engine that takes care of payment on a date after expiry. Do this by
            // appending 'AmericanCS' to the trade type.
            tradeTypeBuilder = cashSettlementExerciseTradeType;

            // Update the maturity date.
            maturity_ = paymentDate;
            maturityType_ = "Payment Date";

        } else {
            if (sameCcy) {
                LOG("Build VanillaOption for trade " << id());
                vanilla = QuantLib::ext::make_shared<QuantLib::VanillaOption>(payoff, exercise);
                tradeTypeBuilder = tradeType_ + "American";
            } else {
                LOG("Build QuantoVanillaOption for trade " << id());
                vanilla = QuantLib::ext::make_shared<QuantLib::VanillaOption>(payoff, exercise);
                if (assetClassUnderlying_ == AssetClass::EQ)
                    tradeTypeBuilder = "QuantoEquityOptionAmerican";
                else
                    QL_FAIL("Option Quanto payoff not supported for " << assetClassUnderlying_ << " class.");
            }
        }
    } else {
        if (forwardDate_ == QuantLib::Date()) {
            // If not European or not cash settled, build QuantLib::VanillaOption.
            if (sameCcy) {
                DLOG("Build VanillaOption for trade " << id());
                vanilla = QuantLib::ext::make_shared<QuantLib::VanillaOption>(payoff, exercise);
            } else {
                DLOG("Build QuantoVanillaOption for trade " << id());
                vanilla = QuantLib::ext::make_shared<QuantLib::QuantoVanillaOption>(payoff, exercise);
                tradeTypeBuilder = tradeType_ + "American";
            }
        } else {
            DLOG("Built VanillaForwardOption for trade " << id());
            vanilla = QuantLib::ext::make_shared<QuantExt::VanillaForwardOption>(payoff, exercise, forwardDate_, paymentDate_);
            if (assetClassUnderlying_ == AssetClass::COM || assetClassUnderlying_ == AssetClass::FX) {
                if (exerciseType == QuantLib::Exercise::Type::European) {
                    tradeTypeBuilder = tradeType_ + "Forward";
                } else if (exerciseType == QuantLib::Exercise::Type::American) {
                    vanilla = QuantLib::ext::make_shared<QuantLib::VanillaOption>(payoff, exercise);
                    tradeTypeBuilder = tradeType_ + "American";
                }
            }
        }

        // If the tradeTypeBuilder has not been modified yet..
        if (tradeTypeBuilder == tradeType_) {
            if (sameCcy)
                tradeTypeBuilder = tradeType_ + (exerciseType == QuantLib::Exercise::Type::European ? "" : "American");
            else
                tradeTypeBuilder = "QuantoFxOption";
        }
    }
    LOG("tradeTypeBuilder set to " << tradeTypeBuilder << " for trade " << id());

    // Generally we need to set the pricing engine here even if the option is expired at build time, since the valuation date
    // might change after build, and we get errors for the edge case valuation date = expiry date for European options.
    QuantLib::ext::shared_ptr<EngineBuilder> builder = engineFactory->builder(tradeTypeBuilder);
    QL_REQUIRE(builder, "No builder found for " << tradeTypeBuilder);

    // Use delegating engine
    if (auto db = QuantLib::ext::dynamic_pointer_cast<DelegatingEngineBuilder>(builder)) {
        delegatingBuilderTrade_ = db->build(this, engineFactory);
        QL_REQUIRE(delegatingBuilderTrade_, "DelegatingEngineBuilder failed for trade type" << tradeTypeBuilder);

        instrument_ = delegatingBuilderTrade_->instrument();
        maturity_ = delegatingBuilderTrade_->maturity();
        npvCurrency_ = delegatingBuilderTrade_->npvCurrency();
        additionalData_ = delegatingBuilderTrade_->additionalData();
        requiredFixings_ = delegatingBuilderTrade_->requiredFixings();
        setSensitivityTemplate(delegatingBuilderTrade_->sensitivityTemplate());
        addProductModelEngine(delegatingBuilderTrade_->productModelEngine());

        return;
    }

    if (sameCcy) {
        QuantLib::ext::shared_ptr<VanillaOptionEngineBuilder> vanillaOptionBuilder =
            QuantLib::ext::dynamic_pointer_cast<VanillaOptionEngineBuilder>(builder);
        QL_REQUIRE(vanillaOptionBuilder != nullptr, "No engine builder found for trade type " << tradeTypeBuilder);

        if (forwardDate_ != Date()) {
            vanilla->setPricingEngine(vanillaOptionBuilder->engine(assetName_, ccy, discountCurve, expiryDate_, false, cashSettlementCurrency));
        } else {
            vanilla->setPricingEngine(vanillaOptionBuilder->engine(assetName_, ccy, discountCurve, expiryDate_, true, cashSettlementCurrency));
        }
        setSensitivityTemplate(*vanillaOptionBuilder);
        addProductModelEngine(*vanillaOptionBuilder);

        configuration = vanillaOptionBuilder->configuration(MarketContext::pricing);
    } else {
        QuantLib::ext::shared_ptr<QuantoVanillaOptionEngineBuilder> quantoVanillaOptionBuilder =
            QuantLib::ext::dynamic_pointer_cast<QuantoVanillaOptionEngineBuilder>(builder);
        QL_REQUIRE(quantoVanillaOptionBuilder != nullptr,
                   "No (Quanto) engine builder found for trade type " << tradeTypeBuilder);

        vanilla->setPricingEngine(quantoVanillaOptionBuilder->engine(assetName_, underlyingCurrency, ccy, expiryDate_));
        setSensitivityTemplate(*quantoVanillaOptionBuilder);
        addProductModelEngine(*quantoVanillaOptionBuilder);

        configuration = quantoVanillaOptionBuilder->configuration(MarketContext::pricing);
    }

    if (cashSettlementExerciseInstrument && cashSettlementExerciseInstrument != vanilla) {
        auto exerciseBuilder = QuantLib::ext::dynamic_pointer_cast<VanillaOptionEngineBuilder>(
            engineFactory->builder(cashSettlementExerciseTradeType));
        QL_REQUIRE(exerciseBuilder, "No engine builder found for trade type " << cashSettlementExerciseTradeType);
        cashSettlementExerciseInstrument->setPricingEngine(
            exerciseBuilder->engine(assetName_, ccy, discountCurve, expiryDate_, true, cashSettlementCurrency));
    }

    setInstrumentWrapper(vanilla, discountCurve, npvCurrency, configuration, engineFactory, builder, exerciseType,
                         cashSettlementPaymentDate, cashSettlementExerciseInstrument);
}

void VanillaOptionTrade::setNotionalAndCurrencies() {
    Currency ccy = CurrencyParser::instance().parseCurrencyWithMinors(currency_);
    npvCurrency_ = ccy.code();
    // Cash settled option with settlementdata
    Settlement::Type settlementType = parseSettlementType(option_.settlement());
    if (settlementType == Settlement::Cash && !option_.cashSettlementCurrency().empty()) {
        npvCurrency_ = option_.cashSettlementCurrency();
    }
    // Notional - we really need todays spot to get the correct notional.
    // But rather than having it move around we use strike * quantity
    notional_ = strike_.value() * quantity_;
    // the following is correct for vanilla (sameCcy = true) and quanto (sameCcy = false)
    notionalCurrency_ = ccy.code();
}

QuantLib::Real VanillaOptionTrade::notional(NotionalType type) const {
    return delegatingBuilderTrade_ != nullptr ? delegatingBuilderTrade_->notional() : Trade::notional();
}

string VanillaOptionTrade::notionalCurrency() const {
    return delegatingBuilderTrade_ != nullptr ? delegatingBuilderTrade_->notionalCurrency() : Trade::notionalCurrency();
}

pair<Exercise::Type, ext::shared_ptr<Exercise>> VanillaOptionTrade::exerciseDetails(
    ext::optional<Exercise::Type> exerciseTypeOverride) {

    const auto& exDates = option_.exerciseDates();
    QL_REQUIRE(exDates.size() == 1, "VanillaOptionTrade::build: expected 1 "
        "exercise date but got " << exDates.size() << ".");
    expiryDate_ = parseDate(exDates.front());
    maturity_ = expiryDate_;
    maturityType_ = "Expiry Date";

    Exercise::Type exerciseType = exerciseTypeOverride ? *exerciseTypeOverride : parseExerciseType(option_.style());

    ext::shared_ptr<Exercise> exercise;
    switch (exerciseType)
    {
    case Exercise::Type::European:
        exercise = ext::make_shared<EuropeanExercise>(expiryDate_);
        break;
    case Exercise::Type::American:
        exercise = ext::make_shared<AmericanExercise>(expiryDate_, option_.payoffAtExpiry());
        break;
    default:
        QL_FAIL("Option style " << option_.style() << " is not supported on VanillaOptionTrade.");
    }

    return {exerciseType, exercise};
}

pair<Option::Type, ext::shared_ptr<StrikedTypePayoff>> VanillaOptionTrade::payoffDetails() const
{
    Option::Type type = parseOptionType(option_.callPut());
    ext::shared_ptr<StrikedTypePayoff> payoff = ext::make_shared<PlainVanillaPayoff>(type, strike_.value());
    return {type, payoff};
}

void VanillaOptionTrade::setInstrumentWrapper(const ext::shared_ptr<Instrument>& mainInstrument,
                                              const string& discountCurve, const Currency& npvCurrency,
                                              const string& configuration,
                                              const ext::shared_ptr<EngineFactory>& engineFactory,
                                              const ext::shared_ptr<EngineBuilder>& builder,
                                              Exercise::Type exerciseType,
                                              const Date& cashSettlementPaymentDate,
                                              const ext::shared_ptr<Instrument>& cashSettlementExerciseInstrument) {
    Position::Type positionType = parsePositionType(option_.longShort());
    Real longShortIndicator = positionType == Position::Long ? 1.0 : -1.0;
    Real mainMultiplier = quantity_ * longShortIndicator;

    // Get any premiums that need to be added to the wrapper.
    vector<ext::shared_ptr<Instrument>> additionalInstruments;
    vector<Real> additionalMultipliers;
    Date lastPremiumDate =
        addPremiums(additionalInstruments, additionalMultipliers, mainMultiplier, option_.premiumData(),
                    -longShortIndicator, npvCurrency, discountCurve, engineFactory, configuration, builder);

    // Update maturity if necessary.
    maturity_ = std::max(maturity_, lastPremiumDate);
    if (maturity_ == lastPremiumDate)
        maturityType_ = "Last Premium Date";

    bool isLong = positionType == Position::Long;
    if (cashSettlementPaymentDate != Date() && exerciseType == Exercise::European) {
        auto exerciseValue = cashSettlementExerciseInstrument
            ? ext::make_shared<CashSettlementExerciseValue>(cashSettlementExerciseInstrument)
            : mainInstrument;
        instrument_ = ext::make_shared<EuropeanOptionWrapper>(
            mainInstrument, isLong, expiryDate_, cashSettlementPaymentDate, false, exerciseValue, quantity_, 1.0,
            additionalInstruments, additionalMultipliers);
    } else if (cashSettlementPaymentDate != Date() && exerciseType == Exercise::American) {
        auto exerciseValue = cashSettlementExerciseInstrument
            ? ext::make_shared<CashSettlementExerciseValue>(cashSettlementExerciseInstrument)
            : mainInstrument;
        instrument_ = ext::make_shared<AmericanOptionWrapper>(
            mainInstrument, isLong, expiryDate_, cashSettlementPaymentDate, false, exerciseValue, quantity_, 1.0,
            additionalInstruments, additionalMultipliers);
    } else {
        instrument_ = ext::make_shared<VanillaInstrument>(
            mainInstrument, mainMultiplier, additionalInstruments, additionalMultipliers);
    }
}

} // namespace data
} // namespace ore
