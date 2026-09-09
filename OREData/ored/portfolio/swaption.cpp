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

#include <ored/utilities/currencyparser.hpp>
#include <ql/cashflows/coupon.hpp>
#include <ql/cashflows/simplecashflow.hpp>
#include <ql/exercise.hpp>
#include <ql/instruments/compositeinstrument.hpp>
#include <ql/time/daycounters/actualactual.hpp>

#include <qle/cashflows/averageonindexedcouponpricer.hpp>
#include <qle/cashflows/interpolatediborcoupon.hpp>
#include <qle/cashflows/overnightindexedcoupon.hpp>
#include <qle/cashflows/scaledcoupon.hpp>
#include <qle/instruments/multilegoption.hpp>
#include <qle/instruments/partialbermudanreplication.hpp>
#include <qle/instruments/rebatedexercise.hpp>
#include <qle/pricingengines/blackmultilegoptionengine.hpp>
#include <qle/pricingengines/numericlgmmultilegoptionengine.hpp>

#include <ored/model/irmodeldata.hpp>
#include <ored/portfolio/builders/swap.hpp>
#include <ored/portfolio/builders/swaption.hpp>
#include <ored/portfolio/optionwrapper.hpp>
#include <ored/portfolio/swaption.hpp>
#include <ored/utilities/indexnametranslator.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/to_string.hpp>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/timer/timer.hpp>

#include <algorithm>

#include <qle/models/representativeswaption.hpp>

using boost::timer::cpu_timer;
using boost::timer::default_places;
using namespace QuantLib;
using std::lower_bound;
using std::sort;

namespace ore {
namespace data {

namespace {
QuantLib::Settlement::Method defaultSettlementMethod(const QuantLib::Settlement::Type t) {
    if (t == QuantLib::Settlement::Physical)
        return QuantLib::Settlement::PhysicalOTC;
    else
        return QuantLib::Settlement::ParYieldCurve; // ql < 1.14 behaviour
}

// This helper functionality checks for constant definitions of the given
// notional, the rates and the spreads. Those fields must have the same values everywhere on all legs.
// Additional to this, the gearing must be equal to one on all floating legs.
// Finally, the floating legs must be of type IborCoupon, InterpolatedIborCoupon,
// OvernightIndexedCoupon or AverageONIndexedCoupon.
// If all those conditions are met, the trade is called standard.
bool areStandardLegs(const vector<vector<ext::shared_ptr<CashFlow>>>& legs) {

    // Fields to be checked on the fixed legs
    Real constNotional = Null<Real>();
    Real constRate = Null<Real>();

    // Fields to be checked on the floating legs
    Real constSpread = Null<Real>();

    for (Size i = 0; i < legs.size(); ++i) {
        for (auto const& c : legs[i]) {

            if (auto cpn = QuantLib::ext::dynamic_pointer_cast<FloatingRateCoupon>(c)) {
                if (constNotional == Null<Real>())
                    constNotional = cpn->nominal();
                else if (!QuantLib::close_enough(cpn->nominal(), constNotional))
                    return false;

                if (!QuantLib::close_enough(cpn->gearing(), 1.00))
                    return false;

                if (constSpread == Null<Real>())
                    constSpread = cpn->spread();
                else if (!QuantLib::close_enough(cpn->spread(), constSpread))
                    return false;

                if (!(QuantLib::ext::dynamic_pointer_cast<IborCoupon>(c)) &&
                    !(QuantLib::ext::dynamic_pointer_cast<QuantExt::InterpolatedIborCoupon>(c)) &&
                    !(QuantLib::ext::dynamic_pointer_cast<QuantExt::OvernightIndexedCoupon>(c)) &&
                    !(QuantLib::ext::dynamic_pointer_cast<QuantExt::AverageONIndexedCoupon>(c)))
                    return false; // The trade must then be a non-standard type like e.g. CMS coupon

                continue;
            }

            if (auto cpn = QuantLib::ext::dynamic_pointer_cast<FixedRateCoupon>(c)) {
                if (constNotional == Null<Real>())
                    constNotional = cpn->nominal();
                else if (!QuantLib::close_enough(cpn->nominal(), constNotional))
                    return false;

                if (constRate == Null<Real>())
                    constRate = cpn->rate();
                else if (!QuantLib::close_enough(cpn->rate(), constRate))
                    return false;

                continue;
            }

            return false; // Coupon could not be cast to one of the two main types
        }
    }

    // Both legs and fields must have been there at least once
    if (constNotional == Null<Real>() || constRate == Null<Real>() || constSpread == Null<Real>())
        return false;

    // If no non-constant field and no other subtlety was found return true
    return true;
}

//! the model calibration qualifier per currency, i.e. the leg's ir index where there is one, the currency otherwise
std::vector<std::string> calibrationQualifiers(const std::vector<std::string>& currencies,
                                               const std::vector<std::vector<Leg>>& legsPerCcy) {
    std::vector<std::string> qualifiers;
    for (Size j = 0; j < currencies.size(); ++j) {
        auto index = getInterestRateIndexFromLegs(legsPerCcy[j]);
        qualifiers.push_back(index.empty() ? currencies[j]
                                           : IndexNameTranslator::instance().oreName(index.front()->name()));
    }
    return qualifiers;
}

//! the model calibration strikes per currency, against the given exercise dates
std::vector<std::vector<Real>> calibrationStrikes(const std::vector<std::vector<Leg>>& legsPerCcy,
                                                  const std::vector<Date>& dates) {
    std::vector<std::vector<Real>> strikes;
    for (auto const& legs : legsPerCcy)
        strikes.push_back(getCalibrationStrikesFromLegs(legs, dates));
    return strikes;
}
} // namespace

std::pair<std::vector<std::string>, std::vector<std::vector<Leg>>>
getLegsPerCurrency(const std::vector<Leg>& legs, const std::vector<std::string>& currencies) {
    QL_REQUIRE(legs.size() == currencies.size(), "Swaption::getLegsPerCurrency(): legs ("
                                                     << legs.size() << ") must match currencies (" << currencies.size()
                                                     << ")");
    std::vector<std::string> differentCcys;
    std::vector<std::vector<Leg>> legsPerCcy;
    for (Size j = 0; j < legs.size(); ++j) {
        Size idx =
            std::distance(differentCcys.begin(), std::find(differentCcys.begin(), differentCcys.end(), currencies[j]));
        if (idx == differentCcys.size()) {
            differentCcys.push_back(currencies[j]);
            legsPerCcy.push_back({});
        }
        legsPerCcy[idx].push_back(legs[j]);
    }
    return std::make_pair(differentCcys, legsPerCcy);
}

std::vector<QuantLib::ext::shared_ptr<InterestRateIndex>> getInterestRateIndexFromLegs(const std::vector<Leg>& legs) {
    std::vector<QuantLib::ext::shared_ptr<InterestRateIndex>> result;
    for (auto const& l : legs) {
        for (auto c : l) {
            if (auto s = QuantLib::ext::dynamic_pointer_cast<QuantExt::ScaledCoupon>(c)) {
                c = s->underlyingCoupon();
            }
            if (auto cpn = QuantLib::ext::dynamic_pointer_cast<FloatingRateCoupon>(c)) {
                if (auto tmp = QuantLib::ext::dynamic_pointer_cast<IborIndex>(cpn->index())) {
                    DLOG("found ibor / ois index '" << tmp->name() << "'");
                    result.push_back(tmp);
                } else if (auto tmp = QuantLib::ext::dynamic_pointer_cast<SwapIndex>(cpn->index())) {
                    DLOG("found cms index " << tmp->name() << ", use key '" << tmp->iborIndex()->name()
                                            << "' to look up vol");
                    result.push_back(tmp->iborIndex());
                } else if (auto tmp = QuantLib::ext::dynamic_pointer_cast<BMAIndex>(cpn->index())) {
                    DLOG("found bma/sifma index '" << tmp->name() << "'");
                    result.push_back(tmp);
                }
            }
        }
    }
    return result;
}

std::vector<QuantLib::Real> getCalibrationStrikesFromLegs(const std::vector<Leg>& legs,
                                                          const std::vector<QuantLib::Date>& dates) {
    std::vector<Real> strikes(dates.size(), Null<Real>());
    for (Size i = 0; i < dates.size(); ++i) {
        Real firstFixedRate = Null<Real>(), lastFixedRate = Null<Real>();
        Real firstFloatSpread = Null<Real>(), lastFloatSpread = Null<Real>();
        Real firstGearing = Null<Real>(), lastGearing = Null<Real>();

        for (auto const& l : legs) {
            for (auto const& ci : l) {

                auto c = ci;

                // unpack scaled coupons
                if (auto scp = QuantLib::ext::dynamic_pointer_cast<QuantExt::ScaledCoupon>(c)) {
                    c = scp->underlyingCoupon();
                }

                if (auto cpn = QuantLib::ext::dynamic_pointer_cast<FixedRateCoupon>(c)) {
                    if (cpn->accrualStartDate() >= dates[i] && firstFixedRate == Null<Real>())
                        firstFixedRate = cpn->rate();
                    lastFixedRate = cpn->rate();
                } else if (auto cpn = QuantLib::ext::dynamic_pointer_cast<FloatingRateCoupon>(c)) {
                    if (cpn->accrualStartDate() >= dates[i] && firstFloatSpread == Null<Real>()) {
                        firstFloatSpread = cpn->spread();
                        firstGearing = cpn->gearing();
                    }
                    lastFloatSpread = cpn->spread();
                    lastGearing = cpn->gearing();
                }
            }
        }
        // if no first fixed rate (float spread) was found, fall back on the last values
        if (firstFixedRate == Null<Real>())
            firstFixedRate = lastFixedRate;
        if (firstFloatSpread == Null<Real>())
            firstFloatSpread = lastFloatSpread;
        // if no first gearing was found, fall back on the last value
        if (firstGearing == Null<Real>())
            firstGearing = lastGearing;
        // construct calibration strike
        if (firstFixedRate != Null<Real>()) {
            strikes[i] = firstFixedRate;
            if (firstFloatSpread != Null<Real>()) {
                strikes[i] -= firstFloatSpread;
            }
        }
        if (firstGearing != Null<Real>())
            strikes[i] /= firstGearing;
        DLOG("calibration strike for ex date "
             << QuantLib::io::iso_date(dates[i]) << " is "
             << (strikes[i] == Null<Real>() ? "ATMF" : std::to_string(strikes[i])) << " (fixed rate "
             << (firstFixedRate == Null<Real>() ? "NA" : std::to_string(firstFixedRate)) << ", spread "
             << (firstFloatSpread == Null<Real>() ? "NA" : std::to_string(firstFloatSpread)) << ", gearing "
             << (firstGearing == Null<Real>() ? "NA" : std::to_string(firstGearing)) << ")");
    }

    return strikes;
}

void Swaption::build(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {

    DLOG("Swaption::build() for " << id());

    // 1 ISDA taxonomy

    additionalData_["isdaAssetClass"] = string("Interest Rate");
    additionalData_["isdaBaseProduct"] = string("Option");
    additionalData_["isdaSubProduct"] = string("Swaption");
    additionalData_["isdaTransaction"] = string("");

    // 1a fill currencies and set notional to null (will be retrieved via notional())

    npvCurrency_ = notionalCurrency_ = "USD"; // only if no legs are given, not relevant in this case

    if (!legData_.empty()) {
        npvCurrency_ = notionalCurrency_ = legData_[0].currency();
    }

    // 2 build underlying swap and copy its required fixings

    underlying_ = QuantLib::ext::make_shared<ore::data::Swap>(Envelope(), legData_);
    underlying_->build(engineFactory);
    requiredFixings_.addData(underlying_->requiredFixings());

    bool isXccy =
        std::set<std::string>(underlying_->legCurrencies().begin(), underlying_->legCurrencies().end()).size() > 1;

    // 3 build the exercise and parse some fields

    DLOG("Swaption::build() for " << id() << ": build exercise");

    exerciseBuilder_ =
        QuantLib::ext::make_shared<ExerciseBuilder>(optionData_, underlying_->legs(), underlying_->legCurrencies());

    exerciseType_ = parseExerciseType(optionData_.style());
    settlementType_ = parseSettlementType(optionData_.settlement());
    settlementMethod_ = optionData_.settlementMethod() == "" ? defaultSettlementMethod(settlementType_)
                                                             : parseSettlementMethod(optionData_.settlementMethod());
    positionType_ = parsePositionType(optionData_.longShort());

    notional_ = Null<Real>();

    Date today = Settings::instance().evaluationDate();
    string discountCurve = envelope().additionalField("discount_curve", false, std::string());

    // 5 if the swaption is exercised (as per option data / exercise data), build the cashflows that remain to be paid

    if (exerciseBuilder_->isExercised()) {
        Date exerciseDate = exerciseBuilder_->exerciseDate();
        maturity_ = std::max(today, exerciseDate); // will be updated below
        maturityType_ = maturity_ == today ? "Today" : "Exercise Date";
        if (optionData_.settlement() == "Physical") {

            // 5.1 if physical exercise, inlcude the "exercise-into" cashflows of the underlying

            for (Size i = 0; i < underlying_->legs().size(); ++i) {
                legs_.push_back(Leg());
                legCurrencies_.push_back(underlying_->legCurrencies()[i]);
                legPayers_.push_back(underlying_->legPayers()[i]);
                for (auto const& c : underlying_->legs()[i]) {
                    if (auto cpn = QuantLib::ext::dynamic_pointer_cast<Coupon>(c)) {
                        Date exerciseAccrualStart = optionData_.midCouponExercise()
                                                        ? exerciseBuilder_->noticeCalendar().advance(
                                                              exerciseDate, exerciseBuilder_->noticePeriod(),
                                                              exerciseBuilder_->noticeConvention())
                                                        : cpn->accrualStartDate();
                        if (exerciseDate <= exerciseAccrualStart && exerciseAccrualStart < cpn->accrualEndDate()) {
                            if (optionData_.midCouponExercise()) {
                                Real midCouponMultiplier =
                                    cpn->dayCounter().yearFraction(exerciseAccrualStart, cpn->accrualEndDate()) /
                                    cpn->dayCounter().yearFraction(cpn->accrualStartDate(), cpn->accrualEndDate());
                                legs_.back().push_back(
                                    QuantLib::ext::make_shared<QuantExt::ScaledCoupon>(midCouponMultiplier, cpn));
                            } else {
                                legs_.back().push_back(c);
                            }
                            maturity_ = std::max(maturity_, c->date());
                            if (maturity_ == c->date())
                                maturityType_ = "Coupon Date";
                            if (notional_ == Null<Real>())
                                notional_ = cpn->nominal();
                        }
                    } else if (exerciseDate <= c->date()) {
                        legs_.back().push_back(c);
                        maturity_ = std::max(maturity_, c->date());
                        if (maturity_ == c->date())
                            maturityType_ = "Coupon Date";
                    }
                }
            }

        } else {

            // 5.2 if cash exercise, include the cashSettlement payment

            if (exerciseBuilder_->cashSettlement()) {
                legs_.push_back(Leg());
                legs_.back().push_back(exerciseBuilder_->cashSettlement());
                legCurrencies_.push_back(exerciseBuilder_->cashSettlementCurrency().empty()
                                             ? npvCurrency_
                                             : exerciseBuilder_->cashSettlementCurrency());
                legPayers_.push_back(false);
                maturity_ = std::max(maturity_, exerciseBuilder_->cashSettlement()->date());
                if (maturity_ == exerciseBuilder_->cashSettlement()->date())
                    maturityType_ = "Cash Settlement Date";
            }
        }

        // 5.3 include the exercise fee payment

        for (auto const& s : exerciseBuilder_->feeSettlement()) {
            legs_.push_back(Leg());
            legs_.back().push_back(s.first);
            legCurrencies_.push_back(s.second.empty() ? npvCurrency_ : s.second);
            legPayers_.push_back(true);
            maturity_ = std::max(maturity_, s.first->date());
            if (maturity_ == s.first->date())
                maturityType_ = "Fee Settlement Date";
        }

        // 5.4 build instrument (as swap), then add unconditional premiums and exit

        QuantLib::ext::shared_ptr<Instrument> swap;
        QuantLib::ext::shared_ptr<EngineBuilder> builderBase;
        if (isXccy) {
            builderBase = engineFactory->builder("CrossCurrencySwap");
            auto builder = QuantLib::ext::dynamic_pointer_cast<CrossCurrencySwapEngineBuilderBase>(builderBase);
            swap = QuantLib::ext::make_shared<QuantExt::CurrencySwap>(
                legs_, legPayers_, parseVectorOfValues(legCurrencies_, std::function<Currency(string)>([](const string& s) {
                    return CurrencyParser::instance().parseCurrency(s);
                })));
            swap->setPricingEngine(
                builder->engine(parseVectorOfValues(legCurrencies_, std::function<Currency(string)>([](const string& s) {
                                    return CurrencyParser::instance().parseCurrency(s);
                                })),
                                CurrencyParser::instance().parseCurrency(npvCurrency_), false, {}));
            setSensitivityTemplate(*builder);
            addProductModelEngine(*builder);
        } else {
            builderBase = engineFactory->builder("Swap");
            auto builder = QuantLib::ext::dynamic_pointer_cast<SwapEngineBuilderBase>(builderBase);
            swap = QuantLib::ext::make_shared<QuantLib::Swap>(legs_, legPayers_);
            swap->setPricingEngine(builder->engine(CurrencyParser::instance().parseCurrency(npvCurrency_),
                                                   envelope().additionalField("discount_curve", false),
                                                   envelope().additionalField("security_spread", false), {}));
            setSensitivityTemplate(*builder);
            addProductModelEngine(*builder);
        }

        std::vector<QuantLib::ext::shared_ptr<Instrument>> additionalInstruments;
        std::vector<Real> additionalMultipliers;
        Date lastPremiumDate = addPremiums(
            additionalInstruments, additionalMultipliers, positionType_ == Position::Long ? 1.0 : -1.0,
            optionData_.premiumData(), positionType_ == Position::Long ? -1.0 : 1.0, CurrencyParser::instance().parseCurrency(npvCurrency_),
            discountCurve, engineFactory, engineFactory->configuration(MarketContext::pricing), builderBase);

        instrument_ = QuantLib::ext::make_shared<VanillaInstrument>(swap, positionType_ == Position::Long ? 1.0 : -1.0,
                                                                    additionalInstruments, additionalMultipliers);
        maturity_ = std::max(maturity_, lastPremiumDate);
        if (maturity_ == lastPremiumDate)
            maturityType_ = "Last Premium Date";
        DLOG("Building exercised swaption done.");
        return;
    } // swaption is exercised

    // 6 if we do not have an active exercise as of today, or no underlying legs we only build unconditional premiums

    if (exerciseBuilder_->exercise() == nullptr || exerciseBuilder_->exercise()->dates().empty() ||
        exerciseBuilder_->exercise()->dates().back() <= today || legData_.empty()) {
        buildWithoutAliveExercise(engineFactory, discountCurve, today);
        return;
    }

    // 7 fill legs, only include coupons after first exercise

    legCurrencies_ = underlying_->legCurrencies();
    legPayers_ = underlying_->legPayers();
    legs_.clear();
    Date firstExerciseDate = exerciseBuilder_->exercise()->dates().front();
    for (auto const& l : underlying_->legs()) {
        legs_.push_back(Leg());
        for (auto const& c : l) {
            if (auto cpn = QuantLib::ext::dynamic_pointer_cast<Coupon>(c)) {
                if (firstExerciseDate <= cpn->accrualStartDate()) {
                    legs_.back().push_back(c);
                }
            } else if (firstExerciseDate <= c->date()) {
                legs_.back().push_back(c);
            }
        }
    }

    if (!lowerNotionalBounds_.empty()) {
        buildPartialBermudan(engineFactory, discountCurve, today, isXccy);
        return;
    }

    // 8 build swaption

    if (settlementType_ == Settlement::Physical) {
        maturity_ = underlying_->maturity();
        maturityType_ = "Underlying Maturity";
    } else {
        maturity_ = exerciseBuilder_->noticeDates().back();
        maturityType_ = "Last Notice Date";
        // cash settlement date if provided
        for (auto d : exerciseBuilder_->settlementDates()) {
            if (d > maturity_) {
                maturity_ = d;
                maturityType_ = "Cash Settlement";
            }
        }
    }

    if (exerciseType_ != Exercise::European && settlementType_ == Settlement::Cash &&
        settlementMethod_ == Settlement::ParYieldCurve)
        WLOG("Cash-settled Bermudan/American Swaption (id = "
             << id() << ") with ParYieldCurve settlement method not supported by Lgm engine. "
             << "Approximate pricing using CollateralizedCashPrice pricing methodology");

    std::vector<QuantLib::Currency> ccys;
    for (auto const& c : underlying_->legCurrencies())
        ccys.push_back(CurrencyParser::instance().parseCurrency(c));
    if (auto rebatedExercise =
            QuantLib::ext::dynamic_pointer_cast<QuantExt::RebatedExercise>(exerciseBuilder_->exercise())) {
        auto const& feeCcys = rebatedExercise->rebateCurrencies();
        for (auto const& feeCcy : feeCcys) {
            QL_REQUIRE(
                feeCcy.empty() || std::find(ccys.begin(), ccys.end(), feeCcy) != ccys.end(),
                "Swaption (id = " << id() << ") has exercise fee currency "
                                   << (feeCcy.empty() ? "<default>" : feeCcy.code())
                                   << " that is not included in the underlying leg currencies.");
        }
    }
    auto swaption = QuantLib::ext::make_shared<QuantExt::MultiLegOption>(
        underlying_->legs(), underlying_->legPayers(), ccys, exerciseBuilder_->exercise(), settlementType_,
        settlementMethod_, exerciseBuilder_->settlementDates(), optionData_.midCouponExercise(),
        exerciseBuilder_->noticePeriod(), exerciseBuilder_->noticeCalendar(), exerciseBuilder_->noticeConvention());

    // 8.1 get builder and fallback builder in case the primary builder does not handle the instrument

    std::string builderType, builderTypeFallback;

    if (exerciseType_ == Exercise::European) {
        builderType = "EuropeanSwaption";
        builderTypeFallback = "BermudanSwaption";
    } else if (exerciseType_ == Exercise::Bermudan) {
        builderType = "BermudanSwaption";
        builderTypeFallback = "BermudanSwaption";
    } else if (exerciseType_ == Exercise::American) {
        builderType = "AmericanSwaption";
        builderTypeFallback = "AmericanSwaption";
    } else {
        QL_FAIL("Swaption:build(): internal error, exercise type not handled.");
    }

    if (!isXccy && !areStandardLegs(underlying_->legs())) {
        builderType += "_NonStandard";
        builderTypeFallback += "_NonStandard";
    }

    if (isXccy) {
        builderType += "_XCcy";
        builderTypeFallback += "_XCcy";
    }

    string pricingProductType = envelope().additionalField("pricing_product_type", false);
    if (!pricingProductType.empty()) {
        builderType = pricingProductType;
        builderTypeFallback = pricingProductType;
    }

    auto swaptionBuilder = resolveEngineBuilder(engineFactory, builderType, builderTypeFallback, *swaption);

    // 8.2 get swap builder

    QuantLib::ext::shared_ptr<PricingEngine> swapEngine;

    if (isXccy) {
        auto swapBuilder = QuantLib::ext::dynamic_pointer_cast<CrossCurrencySwapEngineBuilderBase>(
            engineFactory->builder("CrossCurrencySwap"));
        QL_REQUIRE(swapBuilder, "Swaption::build(): internal error: could not cast to CrossCurrencySwapEngineBuilder");
        swapEngine =
            swapBuilder->engine(parseVectorOfValues(legCurrencies_, std::function<Currency(string)>([](const string& s) {
                                    return CurrencyParser::instance().parseCurrency(s);
                                })),
                                CurrencyParser::instance().parseCurrency(npvCurrency_), false, {});
    } else {
        auto swapBuilder = QuantLib::ext::dynamic_pointer_cast<SwapEngineBuilderBase>(engineFactory->builder("Swap"));
        QL_REQUIRE(swapBuilder, "Swaption::build(): internal error: could not cast to SwapEngineBuilder");
        swapEngine =
            swapBuilder->engine(CurrencyParser::instance().parseCurrency(npvCurrency_), envelope().additionalField("discount_curve", false),
                                envelope().additionalField("security_spread", false), {});
    }

    // 9.1  determine qualifiers, calibration strikes, ir, fx (if applicable, ATMF), exercise dates, maturities

    auto dates = exerciseBuilder_->noticeDates();
    std::vector<Date> maturities(dates.size(), underlying_->maturity());

    auto [differentCurrencies, legsPerCcy] = getLegsPerCurrency(underlying_->legs(), underlying_->legCurrencies());

    std::vector<std::string> qualifiers = calibrationQualifiers(differentCurrencies, legsPerCcy);
    std::vector<std::vector<Real>> strikes = calibrationStrikes(legsPerCcy, dates);

    // 9.2 overwrite strikes and maturities for delta-gamma-adjusted calibration strategy

    auto calibrationStrategy =
        parseCalibrationStrategy(swaptionBuilder->modelParameter("CalibrationStrategy", {}, false, "None"));
    if (calibrationStrategy == CalibrationStrategy::DeltaGammaAdjusted) {
        QL_REQUIRE(!isXccy, "Swaption::build(): calibration strategy DeltaGammaAdjusted not applicable to xccy "
                            "swaptions. Update your pricing engine config.");
        auto underlyingMatched = buildRepresentativeSwaptions(engineFactory, qualifiers.front());
        dates.clear();
        maturities.clear();
        strikes.clear();
        strikes.push_back({});
        for (const auto& swaption : underlyingMatched) {
            dates.push_back(swaption->exercise()->dates().front());
            maturities.push_back(swaption->underlying()->maturityDate());
            strikes.back().push_back(swaption->underlying()->fixedRate());
            DLOG("got representative swap: expiry "
                 << QuantLib::io::iso_date(dates.back()) << ", maturity " << maturities.back()
                 << ", strike " << strikes.back().back() << ", notional " << swaption->underlying()->nominal());
        }
    }

    // 9.2 build underlying swaps, add premiums, build option wrapper

    auto underlyingSwaps = buildUnderlyingSwaps(swapEngine, exerciseBuilder_->noticeDates(), isXccy);

    std::vector<QuantLib::ext::shared_ptr<Instrument>> additionalInstruments;
    std::vector<Real> additionalMultipliers;
    Real multiplier = positionType_ == Position::Long ? 1.0 : -1.0;
    Date lastPremiumDate =
        addPremiums(additionalInstruments, additionalMultipliers, multiplier, optionData_.premiumData(), -multiplier,
                    CurrencyParser::instance().parseCurrency(npvCurrency_), discountCurve, engineFactory,
                    swaptionBuilder->configuration(MarketContext::pricing), swaptionBuilder);

    instrument_ = QuantLib::ext::make_shared<BermudanOptionWrapper>(
        swaption, positionType_ == Position::Long ? true : false, exerciseBuilder_->noticeDates(),
        exerciseBuilder_->settlementDates(), settlementType_ == Settlement::Physical ? true : false, underlyingSwaps,
        1.0, 1.0, additionalInstruments, additionalMultipliers);

    maturity_ = std::max(maturity_, lastPremiumDate);
    if (maturity_ == lastPremiumDate)
        maturityType_ = "Last Premium Date";

    // 9.4 get engine and set it

    QuantLib::ext::shared_ptr<PricingEngine> swaptionEngine;
    swaptionEngine = swaptionBuilder->engine(
        id(), qualifiers, dates, maturities, strikes,
        std::vector<std::vector<Real>>(differentCurrencies.size() - 1, std::vector<Real>(dates.size(), Null<Real>())),
        exerciseType_ == Exercise::American, envelope().additionalField("discount_curve", false),
        envelope().additionalField("security_spread", false), std::monostate());

    swaption->setPricingEngine(swaptionEngine);
    setSensitivityTemplate(*swaptionBuilder);
    addProductModelEngine(*swaptionBuilder);

    DLOG("Building Swaption done");
}

void Swaption::buildWithoutAliveExercise(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory,
                                         const std::string& discountCurve, const Date& today) {
    legs_ = {{QuantLib::ext::make_shared<QuantLib::SimpleCashFlow>(0.0, today)}};
    legCurrencies_.clear();
    legPayers_.clear();
    legCurrencies_.push_back(npvCurrency_);
    legPayers_.push_back(false);
    maturity_ = today;
    maturityType_ = "Today";
    auto builder = QuantLib::ext::dynamic_pointer_cast<SwapEngineBuilderBase>(engineFactory->builder("Swap"));
    auto swap = QuantLib::ext::make_shared<QuantLib::Swap>(legs_, legPayers_);
    swap->setPricingEngine(builder->engine(CurrencyParser::instance().parseCurrency(npvCurrency_),
                                           envelope().additionalField("discount_curve", false),
                                           envelope().additionalField("security_spread", false), {}));
    std::vector<QuantLib::ext::shared_ptr<Instrument>> additionalInstruments;
    std::vector<Real> additionalMultipliers;
    Date lastPremiumDate = addPremiums(
        additionalInstruments, additionalMultipliers, positionType_ == Position::Long ? 1.0 : -1.0,
        optionData_.premiumData(), positionType_ == Position::Long ? -1.0 : 1.0, CurrencyParser::instance().parseCurrency(npvCurrency_),
        discountCurve, engineFactory, engineFactory->configuration(MarketContext::pricing), builder);
    instrument_ = QuantLib::ext::make_shared<VanillaInstrument>(swap, positionType_ == Position::Long ? 1.0 : -1.0,
                                                                additionalInstruments, additionalMultipliers);
    setSensitivityTemplate(*builder);
    addProductModelEngine(*builder);
    maturity_ = std::max(maturity_, lastPremiumDate);
    if (maturity_ == lastPremiumDate)
        maturityType_ = "Last Premium Date";
    DLOG("Building (non-exercised) swaption without alive exercise dates done.");
}

QuantLib::ext::shared_ptr<SwaptionEngineBuilder>
Swaption::resolveEngineBuilder(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory,
                               const std::string& builderType, const std::string& builderTypeFallback,
                               const QuantExt::MultiLegOption& instrument) const {

    auto logPrecheck = [](const std::string& type, const bool handled, const std::vector<std::string>& messages) {
        DLOG("Getting builder for '" << type << "', handles instrument: " << std::boolalpha << handled << ", got "
                                     << messages.size() << " builder precheck messages:");
        for (auto const& m : messages) {
            DLOG(m);
        }
    };

    auto builder = QuantLib::ext::dynamic_pointer_cast<SwaptionEngineBuilder>(engineFactory->builder(builderType));
    QL_REQUIRE(builder, "Swaption::build(): internal error: could not cast to SwaptionEngineBuilder for builder '"
                            << builderType << "'");

    std::vector<std::string> builderPrecheckMessages;
    auto builderHandlesInstrument = builder->instrumentIsHandled(instrument, builderPrecheckMessages);
    logPrecheck(builderType, builderHandlesInstrument, builderPrecheckMessages);

    if (!builderHandlesInstrument) {
        builder =
            QuantLib::ext::dynamic_pointer_cast<SwaptionEngineBuilder>(engineFactory->builder(builderTypeFallback));
        QL_REQUIRE(builder, "Swaption::build(): internal error: could not cast to SwaptionEngineBuilder for fallback "
                            "builder '"
                                << builderTypeFallback << "'");
        builderPrecheckMessages.clear();
        builderHandlesInstrument = builder->instrumentIsHandled(instrument, builderPrecheckMessages);
        logPrecheck(builderTypeFallback, builderHandlesInstrument, builderPrecheckMessages);
        QL_REQUIRE(builderHandlesInstrument, "Swaption::build(): instrument not handled by builder or fallback "
                                             "builder, see log file for builder precheck messages.");
    }

    return builder;
}

void Swaption::buildPartialBermudan(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory,
                                    const std::string& discountCurve, const Date& today, const bool isXccy) {

    QL_REQUIRE(optionData_.style() == "Bermudan",
               "Swaption " << id() << ": partial Bermudan swaptions require Style=Bermudan");
    QL_REQUIRE(settlementType_ == Settlement::Physical,
               "Swaption " << id() << ": partial Bermudan swaptions require Physical settlement");
    QL_REQUIRE(!isXccy, "Swaption " << id() << ": cross-currency partial Bermudan swaptions are not supported");
    QL_REQUIRE(optionData_.exerciseFees().empty() && exerciseBuilder_->feeSettlement().empty(),
               "Swaption " << id() << ": exercise fees and rebates are not supported for partial Bermudan swaptions");

    std::set<std::string> currencies(legCurrencies_.begin(), legCurrencies_.end());
    QL_REQUIRE(currencies.size() == 1,
               "Swaption " << id() << ": partial Bermudan swaptions require a single leg currency");
    const std::string currency = *currencies.begin();

    for (const auto& [boundsCcy, bounds] : lowerNotionalBounds_) {
        QL_REQUIRE(boundsCcy.empty() || boundsCcy == currency,
                   "Swaption " << id() << ": lower notional bounds are given for currency '" << boundsCcy
                               << "', which is not used by any leg (leg currency is '" << currency << "')");
    }

    auto boundsIt = lowerNotionalBounds_.find(currency);
    if (boundsIt == lowerNotionalBounds_.end())
        boundsIt = lowerNotionalBounds_.find(std::string());
    QL_REQUIRE(boundsIt != lowerNotionalBounds_.end(),
               "Swaption " << id() << ": no lower notional bounds found for currency '" << currency << "'");

    const auto& lowerBounds = boundsIt->second.bounds;
    const auto& lowerBoundDateStrings = boundsIt->second.startDates;
    QL_REQUIRE(!lowerBounds.empty(),
               "Swaption " << id() << ": lower notional bounds for currency '" << currency << "' are empty");
    QL_REQUIRE(lowerBoundDateStrings.empty() || lowerBoundDateStrings.front().empty(),
               "Swaption " << id() << ": the first lower bound start date must be empty");

    Date firstCouponAccrualStart = Date::maxDate();
    Real initialNotional = Null<Real>();
    for (const auto& leg : underlying_->legs()) {
        for (const auto& cashflow : leg) {
            if (auto coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(cashflow)) {
                if (coupon->accrualStartDate() < firstCouponAccrualStart) {
                    firstCouponAccrualStart = coupon->accrualStartDate();
                    initialNotional = coupon->nominal();
                }
            }
        }
    }
    QL_REQUIRE(firstCouponAccrualStart != Date::maxDate(),
               "Swaption " << id() << ": partial Bermudan underlying contains no coupons");
    QL_REQUIRE(initialNotional != Null<Real>(),
               "Swaption " << id() << ": partial Bermudan underlying has no initial notional");

    /* The bounds are priced against the alive notice dates only. A bound starting before the first alive notice
       date keeps its exercise window open, so it is clamped to that date rather than dropped. */
    const std::vector<Date>& noticeDates = exerciseBuilder_->noticeDates();
    QL_REQUIRE(!noticeDates.empty(), "Swaption " << id() << ": no alive notice dates");

    std::vector<Date> lowerBoundStartDates;
    lowerBoundStartDates.reserve(lowerBounds.size());
    for (Size i = 0; i < lowerBounds.size(); ++i) {
        Date startDate;
        if (i == 0) {
            startDate = firstCouponAccrualStart;
        } else {
            QL_REQUIRE(i < lowerBoundDateStrings.size() && !lowerBoundDateStrings[i].empty(),
                       "Swaption " << id() << ": lower bound start date is missing at index " << i);
            startDate = parseDate(lowerBoundDateStrings[i]);
        }
        lowerBoundStartDates.push_back(std::max(startDate, noticeDates.front()));
    }

    auto basket = QuantExt::generatePartialBermudanReplication(
        legs_, legPayers_, parseVectorOfValues(legCurrencies_, std::function<Currency(string)>([](const string& s) {
            return CurrencyParser::instance().parseCurrency(s);
        })),
        lowerBounds, lowerBoundStartDates, noticeDates, initialNotional);

    if (basket.empty()) {
        buildWithoutAliveExercise(engineFactory, discountCurve, today);
        return;
    }

    maturity_ = underlying_->maturity();
    maturityType_ = "Underlying Maturity";

    // the basket elements are physically settled Bermudans, so there is no European or xccy builder to select

    std::string builderType = "BermudanSwaption";
    if (!areStandardLegs(underlying_->legs()))
        builderType += "_NonStandard";

    string pricingProductType = envelope().additionalField("pricing_product_type", false);
    if (!pricingProductType.empty())
        builderType = pricingProductType;

    auto swaptionBuilder = resolveEngineBuilder(engineFactory, builderType, builderType, *basket.front());

    std::set<Date> allBasketDates;
    Date maxBasketMaturity = Date::minDate();
    for (const auto& element : basket) {
        auto exercise = QuantLib::ext::dynamic_pointer_cast<BermudanExercise>(element->exercise());
        QL_REQUIRE(exercise, "Swaption " << id() << ": internal partial Bermudan exercise is not Bermudan");
        allBasketDates.insert(exercise->dates().begin(), exercise->dates().end());
        maxBasketMaturity = std::max(maxBasketMaturity, element->maturityDate());
    }

    std::vector<Date> modelDates(allBasketDates.begin(), allBasketDates.end());
    std::vector<Date> modelMaturities(modelDates.size(), maxBasketMaturity);

    auto [differentCurrencies, legsPerCcy] = getLegsPerCurrency(legs_, legCurrencies_);
    std::vector<std::string> qualifiers = calibrationQualifiers(differentCurrencies, legsPerCcy);
    std::vector<std::vector<Real>> strikes = calibrationStrikes(legsPerCcy, modelDates);

    /* With GlobalModel the whole basket shares one model calibrated to the union of the exercise dates, otherwise
       each element gets its own model calibrated to its own dates, see ADR-0012. */

    bool useGlobalModel = parseBool(swaptionBuilder->modelParameter("GlobalModel", {}, false, "true"));
    CamOrLgmModel globalModel;
    if (useGlobalModel) {
        globalModel = model(swaptionBuilder.get(), id() + "_0", qualifiers, modelDates, modelMaturities, strikes,
                            std::vector<std::vector<Real>>(differentCurrencies.size() - 1,
                                                           std::vector<Real>(modelDates.size(), Null<Real>())),
                            false, swaptionBuilder->discretization());
    }

    auto qlInstr = QuantLib::ext::make_shared<QuantLib::CompositeInstrument>();
    for (Size i = 0; i < basket.size(); ++i) {
        std::vector<Date> dates = useGlobalModel ? modelDates : basket[i]->exercise()->dates();
        std::vector<Date> maturities =
            useGlobalModel ? modelMaturities : std::vector<Date>(dates.size(), basket[i]->maturityDate());
        std::vector<std::vector<Real>> basketStrikes = useGlobalModel ? strikes : calibrationStrikes(legsPerCcy, dates);
        std::vector<std::vector<Real>> fxStrikes(differentCurrencies.size() - 1,
                                                 std::vector<Real>(dates.size(), Null<Real>()));

        /* SwaptionEngineBuilder::keyImpl returns the raw id when idBasedKey_ is true, so the _i suffix is what
           stops every element being handed the model calibrated for the first one. */

        basket[i]->setPricingEngine(swaptionBuilder->engine(
            id() + "_" + std::to_string(i), qualifiers, dates, maturities, basketStrikes, fxStrikes, false,
            envelope().additionalField("discount_curve", false),
            envelope().additionalField("security_spread", false), globalModel));
        qlInstr->add(basket[i]);
    }

    std::vector<QuantLib::ext::shared_ptr<Instrument>> additionalInstruments;
    std::vector<Real> additionalMultipliers;
    Real multiplier = positionType_ == Position::Long ? 1.0 : -1.0;
    Date lastPremiumDate =
        addPremiums(additionalInstruments, additionalMultipliers, multiplier, optionData_.premiumData(), -multiplier,
                    CurrencyParser::instance().parseCurrency(npvCurrency_), discountCurve, engineFactory,
                    swaptionBuilder->configuration(MarketContext::pricing), swaptionBuilder);
    instrument_ = QuantLib::ext::make_shared<VanillaInstrument>(qlInstr, multiplier, additionalInstruments,
                                                                additionalMultipliers);
    maturity_ = std::max(maturity_, lastPremiumDate);
    if (maturity_ == lastPremiumDate)
        maturityType_ = "Last Premium Date";

    DLOG("replicatingSwaptionNo,firstExerciseDate,notional,start,end");
    for (Size i = 0; i < basket.size(); ++i) {
        QuantLib::ext::shared_ptr<Coupon> firstCoupon, lastCoupon;
        for (const auto& leg : basket[i]->legs()) {
            for (const auto& cashflow : leg) {
                if (auto coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(cashflow)) {
                    if (!firstCoupon)
                        firstCoupon = coupon;
                    lastCoupon = coupon;
                }
            }
        }
        QL_REQUIRE(firstCoupon && lastCoupon,
                   "Swaption " << id() << ": partial Bermudan basket element contains no coupon");
        DLOG(i << "," << QuantLib::io::iso_date(basket[i]->exercise()->dates().front()) << ","
               << firstCoupon->nominal() << "," << QuantLib::io::iso_date(firstCoupon->accrualStartDate()) << ","
               << QuantLib::io::iso_date(lastCoupon->accrualEndDate()));
    }

    setSensitivityTemplate(*swaptionBuilder);
    addProductModelEngine(*swaptionBuilder);
    DLOG("Building partial Bermudan Swaption done.");
}

std::vector<QuantLib::ext::shared_ptr<QuantLib::Swaption>>
Swaption::buildRepresentativeSwaptions(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory,
                                       const std::string& qualifier) {
    auto market = QuantLib::ext::dynamic_pointer_cast<Market>(engineFactory->market());
    auto configuration = engineFactory->configuration(MarketContext::pricing);
    Handle<SwapIndex> swapIndex = market->swapIndex(market->swapIndexBase(qualifier, configuration), configuration);
    Handle<YieldTermStructure> discountCurve = swapIndex->discountingTermStructure();
    QuantExt::RepresentativeSwaptionMatcher matcher(underlying_->legs(), underlying_->legPayers(), *swapIndex, true,
                                                    discountCurve, 0.0);
    std::vector<QuantLib::ext::shared_ptr<QuantLib::Swaption>> swaptions;
    for (Size i = 0; i < exerciseBuilder_->noticeDates().size(); ++i) {
        Date ed = exerciseBuilder_->noticeDates()[i];
        if (auto tmp = matcher.representativeSwaption(
                ed, QuantExt::RepresentativeSwaptionMatcher::InclusionCriterion::AccrualStartGeqExercise))
            swaptions.push_back(tmp);
    }
    return swaptions;
}

std::vector<QuantLib::ext::shared_ptr<Instrument>>
Swaption::buildUnderlyingSwaps(const QuantLib::ext::shared_ptr<PricingEngine>& swapEngine,
                               const std::vector<Date>& exerciseDates, const bool isXccy) {

    std::vector<QuantLib::ext::shared_ptr<Instrument>> swaps;

    for (Size i = 0; i < exerciseDates.size(); ++i) {

        std::vector<Leg> legs = underlying_->legs();
        std::vector<bool> payer = underlying_->legPayers();
        std::vector<Currency> ccys =
            parseVectorOfValues(underlying_->legCurrencies(), std::function<Currency(string)>([](const string& s) {
                return CurrencyParser::instance().parseCurrency(s);
            }));

        for (Size j = 0; j < legs.size(); ++j) {
            Date ed = exerciseDates[i];
            auto it = std::lower_bound(legs[j].begin(), legs[j].end(), exerciseDates[i],
                                       [&ed](const QuantLib::ext::shared_ptr<CashFlow>& c, const Date& d) {
                                           if (auto cpn = QuantLib::ext::dynamic_pointer_cast<Coupon>(c)) {
                                               return cpn->accrualStartDate() < ed;
                                           } else {
                                               return c->date() < ed;
                                           }
                                       });
            if (it != legs[j].begin())
                --it;
            legs[j].erase(legs[j].begin(), it);
        }

        QuantLib::ext::shared_ptr<Instrument> newSwap;
        if (isXccy) {
            newSwap = QuantLib::ext::make_shared<QuantExt::CurrencySwap>(legs, payer, ccys);

        } else {
            newSwap = QuantLib::ext::make_shared<QuantLib::Swap>(legs, payer);
        }

        if (swapEngine != nullptr) {
            newSwap->setPricingEngine(swapEngine);
        }

        swaps.push_back(newSwap);

        for (auto const& l : legs) {
            if (l.empty()) {
                WLOG("Added empty leg to underlying swap for exercise " << QuantLib::io::iso_date(exerciseDates[i])
                                                                        << "!");
            } else {
                Date d;
                if (auto cpn = QuantLib::ext::dynamic_pointer_cast<Coupon>(l.front())) {
                    d = cpn->accrualStartDate();
                } else {
                    d = l.front()->date();
                }
                DLOG("Added leg with start date " << QuantLib::io::iso_date(d) << " for exercise "
                                                  << QuantLib::io::iso_date(exerciseDates[i]));
            }
        }
    }
    return swaps;
}

QuantLib::Real Swaption::notional(NotionalType type) const {
    Real tmp = 0.0;
    for (auto const& l : underlying_->legs()) {
        tmp = std::max(tmp, currentNotional(l));
    }
    return tmp;
}

bool Swaption::isExercised() const { return exerciseBuilder_->isExercised(); }

const std::map<std::string, QuantLib::ext::any>& Swaption::additionalData() const {
    // use the build time as of date to determine current notionals
    Date asof = Settings::instance().evaluationDate();
    for (Size i = 0; i < std::min(legData_.size(), legs_.size()); ++i) {
        string legID = to_string(i + 1);
        additionalData_["legType[" + legID + "]"] = ore::data::to_string(legData_[i].legType());
        additionalData_["isPayer[" + legID + "]"] = legData_[i].isPayer();
        additionalData_["notionalCurrency[" + legID + "]"] = legData_[i].currency();
        for (Size j = 0; j < legs_[i].size(); ++j) {
            QuantLib::ext::shared_ptr<CashFlow> flow = legs_[i][j];
            QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(flow);
            // pick flow with the earliest future accrual period end date on this leg
            auto date = (coupon) ? coupon->accrualEndDate() : flow->date();
            if (date > asof) {
                additionalData_["amount[" + legID + "]"] = flow->amount();
                additionalData_["paymentDate[" + legID + "]"] = to_string(flow->date());
                if (coupon) {
                    additionalData_["currentNotional[" + legID + "]"] = coupon->nominal();
                    additionalData_["rate[" + legID + "]"] = coupon->rate();
                    QuantLib::ext::shared_ptr<FloatingRateCoupon> frc =
                        QuantLib::ext::dynamic_pointer_cast<FloatingRateCoupon>(flow);
                    if (frc) {
                        additionalData_["index[" + legID + "]"] = frc->index()->name();
                        additionalData_["spread[" + legID + "]"] = frc->spread();
                    }
                }
                break;
            }
        }
        if (legs_[i].size() > 0) {
            QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(legs_[i][0]);
            if (coupon)
                additionalData_["originalNotional[" + legID + "]"] = coupon->nominal();
        }
    }

    // ATM forward and spread correction of the full underlying swap
    if (underlying_) {
        try {
            const auto& underlyingAd = underlying_->additionalData();
            auto itAtm = underlyingAd.find("atmForward");
            if (itAtm != underlyingAd.end()) {
                additionalData_["atmForward"] = itAtm->second;
            }
            auto itSpread = underlyingAd.find("spreadCorrection");
            if (itSpread != underlyingAd.end()) {
                additionalData_["spreadCorrection"] = itSpread->second;
            }
        } catch (const std::exception& e) {
            DLOG("Could not retrieve atmForward/spreadCorrection from underlying swap for Swaption " << id() << ": "
                                                                                                     << e.what());
        }
    }

    return additionalData_;
}

void Swaption::fromXML(XMLNode* node) {
    Trade::fromXML(node);
    XMLNode* swapNode = XMLUtils::getChildNode(node, "SwaptionData");
    optionData_.fromXML(XMLUtils::getChildNode(swapNode, "OptionData"));
    lowerNotionalBounds_.clear();
    for (auto n : XMLUtils::getChildrenNodes(swapNode, "LowerNotionalBounds")) {
        auto ccy = XMLUtils::getAttribute(n, "currency");
        std::vector<std::string> tmpDates;
        auto tmpBounds = XMLUtils::getChildrenValuesWithAttributes<Real>(
            n, std::string(), "Notional", "startDate", tmpDates, &parseReal);
        lowerNotionalBounds_[ccy] = NotionalBoundSchedule{tmpBounds, tmpDates};
    }
    legData_.clear();
    vector<XMLNode*> nodes = XMLUtils::getChildrenNodes(swapNode, "LegData");
    for (Size i = 0; i < nodes.size(); i++) {
        LegData ld;
        ld.fromXML(nodes[i]);
        legData_.push_back(ld);
    }
}

XMLNode* Swaption::toXML(XMLDocument& doc) const {
    XMLNode* node = Trade::toXML(doc);
    XMLNode* swaptionNode = doc.allocNode("SwaptionData");
    XMLUtils::appendNode(node, swaptionNode);

    XMLUtils::appendNode(swaptionNode, optionData_.toXML(doc));
    for (auto const& [ccy, bounds] : lowerNotionalBounds_) {
        auto n = doc.allocNode("LowerNotionalBounds");
        XMLUtils::addAttribute(doc, n, "currency", ccy);
        XMLUtils::addChildrenWithOptionalAttributes(doc, n, std::string(), "Notional", bounds.bounds, "startDate",
                                                    bounds.startDates);
        XMLUtils::appendNode(swaptionNode, n);
    }
    for (Size i = 0; i < legData_.size(); i++)
        XMLUtils::appendNode(swaptionNode, legData_[i].toXML(doc));

    return node;
}

map<AssetClass, set<string>>
Swaption::underlyingIndices(const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceDataManager) const {
    map<AssetClass, set<string>> result;
    if (underlying_)
        result = underlying_->underlyingIndices();
    if (auto s = envelope().additionalField("security_spread", false); !s.empty())
        result[AssetClass::BOND] = {s};
    return result;
}

} // namespace data
} // namespace ore
