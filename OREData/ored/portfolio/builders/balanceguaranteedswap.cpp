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

#include <ored/model/lgmbuilder.hpp>
#include <ored/portfolio/builders/balanceguaranteedswap.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/to_string.hpp>

#include <qle/pricingengines/numericlgmbgsflexiswapengine.hpp>

#include <ql/quotes/compositequote.hpp>
#include <ql/pricingengines/swap/discountingswapengine.hpp>

namespace ore {
namespace data {

QuantLib::Handle<QuantExt::LGM> FlexiSwapBGSLGMGridEngineBuilderBase::model(const string& id, const string& key,
                                                                                const std::vector<Date>& expiries,
                                                                                const Date& maturity,
                                                                                const std::vector<Real>& strikes) {

    // TODO this is the same as in LGMBermudanSwaptionEngineBuilder::model(), factor the model building out

    DLOG("Get model data");
    auto calibration = parseCalibrationType(modelParameter("Calibration"));
    auto calibrationStrategy = parseCalibrationStrategy(modelParameter("CalibrationStrategy"));
    std::string referenceCalibrationGrid = modelParameter("ReferenceCalibrationGrid", {}, false, "");
    Real lambda = parseReal(modelParameter("Reversion"));
    vector<Real> sigma = parseListOfValues<Real>(modelParameter("Volatility"), &parseReal);
    vector<Real> sigmaTimes = parseListOfValues<Real>(modelParameter("VolatilityTimes", {}, false), &parseReal);
    QL_REQUIRE(sigma.size() == sigmaTimes.size() + 1, "there must be n+1 volatilities (" << sigma.size()
                                                                                         << ") for n volatility times ("
                                                                                         << sigmaTimes.size() << ")");
    Real tolerance = parseReal(modelParameter("Tolerance"));
    auto reversionType = parseReversionType(modelParameter("ReversionType"));
    auto volatilityType = parseVolatilityType(modelParameter("VolatilityType"));
    bool continueOnCalibrationError = globalParameters_.count("ContinueOnCalibrationError") > 0 &&
                                      parseBool(globalParameters_.at("ContinueOnCalibrationError"));
    bool allowModelFallbacks =
        globalParameters_.count("AllowModelFallbakcs") > 0 && parseBool(globalParameters_.at("AllowModelFallbacks"));

    Real maxAtmStdDev = parseReal(modelParameter("MaxAtmStdDev", {}, false, "3.0"));

    auto data = QuantLib::ext::make_shared<IrLgmData>();

    // check for allowed calibration / bermudan strategy settings
    std::vector<std::pair<CalibrationType, CalibrationStrategy>> validCalPairs = {
        {CalibrationType::None, CalibrationStrategy::None},
        {CalibrationType::Bootstrap, CalibrationStrategy::CoterminalATM},
        {CalibrationType::Bootstrap, CalibrationStrategy::CoterminalDealStrike},
        {CalibrationType::BestFit, CalibrationStrategy::CoterminalATM},
        {CalibrationType::BestFit, CalibrationStrategy::CoterminalDealStrike}};

    QL_REQUIRE(std::find(validCalPairs.begin(), validCalPairs.end(),
                         std::make_pair(calibration, calibrationStrategy)) != validCalPairs.end(),
               "Calibration (" << calibration << ") and CalibrationStrategy (" << calibrationStrategy
                               << ") are not allowed in this combination");

    // compute horizon shift
    Real shiftHorizon = parseReal(modelParameter("ShiftHorizon", {}, false, "0.5"));
    Date today = Settings::instance().evaluationDate();
    shiftHorizon = ActualActual(ActualActual::ISDA).yearFraction(today, maturity) * shiftHorizon;

    // Default: no calibration, constant lambda and sigma from engine configuration
    data->reset();
    data->qualifier() = key;
    data->calibrateH() = false;
    data->hParamType() = ParamType::Constant;
    data->hValues() = {lambda};
    data->reversionType() = reversionType;
    data->calibrateA() = false;
    data->aParamType() = ParamType::Piecewise;
    data->aValues() = sigma;
    data->aTimes() = sigmaTimes;
    data->volatilityType() = volatilityType;
    data->calibrationType() = calibration;
    data->setShiftHorizon(shiftHorizon);

    if (calibrationStrategy == CalibrationStrategy::CoterminalATM ||
        calibrationStrategy == CalibrationStrategy::CoterminalDealStrike) {
        DLOG("Build LgmData for co-terminal specification");
        vector<string> expiryDates, termDates;
        for (Size i = 0; i < expiries.size(); ++i) {
            expiryDates.push_back(to_string(expiries[i]));
            termDates.push_back(to_string(maturity));
        }
        data->optionExpiries() = expiryDates;
        data->optionTerms() = termDates;
        data->optionStrikes().resize(expiryDates.size(), "ATM");
        if (calibrationStrategy == CalibrationStrategy::CoterminalDealStrike) {
            for (Size i = 0; i < expiryDates.size(); ++i) {
                if (strikes[i] != Null<Real>())
                    data->optionStrikes()[i] = std::to_string(strikes[i]);
            }
        }
        if (calibration == CalibrationType::Bootstrap) {
            DLOG("Calibrate piecewise alpha");
            data->calibrationType() = CalibrationType::Bootstrap;
            data->calibrateH() = false;
            data->hParamType() = ParamType::Constant;
            data->hValues() = {lambda};
            data->calibrateA() = true;
            data->aParamType() = ParamType::Piecewise;
            data->aValues() = {sigma};
        } else if (calibration == CalibrationType::BestFit) {
            DLOG("Calibrate constant sigma");
            data->calibrationType() = CalibrationType::BestFit;
            data->calibrateH() = false;
            data->hParamType() = ParamType::Constant;
            data->hValues() = {lambda};
            data->calibrateA() = true;
            data->aParamType() = ParamType::Constant;
            data->aValues() = {sigma};
        } else
            QL_FAIL("choice of calibration type invalid");
    }

    // Build model
    DLOG("Build LGM model");

    auto rt = globalParameters_.find("RunType");
    bool allowChangingFallbacks =
        rt != globalParameters_.end() && rt->second != "SensitivityDelta" && rt->second != "SensitivityDeltaGamma";

    QuantLib::ext::shared_ptr<LgmBuilder> calib = QuantLib::ext::make_shared<LgmBuilder>(
        market_, data, configuration(MarketContext::irCalibration), tolerance, continueOnCalibrationError,
        referenceCalibrationGrid, generateAdditionalResults(), id, BlackCalibrationHelper::RelativePriceError,
        allowChangingFallbacks, allowModelFallbacks,
        globalParameters_.count("Calibrate") != 0 && !parseBool(globalParameters_.at("Calibrate")), maxAtmStdDev);

    engineFactory()->modelBuilders().insert(std::make_pair(id, calib));

    return calib->modelAsLgm();
}

QuantLib::ext::shared_ptr<PricingEngine>
FlexiSwapBGSDiscountingEngineBuilderBase::engineImpl(const string& id, const string& id2, const string& key,
                                                     const std::vector<Date>& expiries, const Date& maturity,
                                                     const std::vector<Real>& strikes) {
    DLOG("Building Discounting Flexi Swap engine for trade " << id);
    DLOG("Build engine (configuration " << configuration(MarketContext::pricing) << ")");
    QuantLib::ext::shared_ptr<IborIndex> index;
    string ccy = tryParseIborIndex(key, index) ? index->currency().code() : key;
    Handle<YieldTermStructure> dscCurve = market_->discountCurve(ccy, configuration(MarketContext::pricing));
    return QuantLib::ext::make_shared<QuantLib::DiscountingSwapEngine>(dscCurve);
}

QuantLib::ext::shared_ptr<PricingEngine>
BalanceGuaranteedSwapFlexiSwapLGMGridEngineBuilder::engineImpl(const string& id, const string& id2, const string& ccy,
                                                               const std::vector<Date>& expiries, const Date& maturity,
                                                               const std::vector<Real>& strikes) {
    DLOG("Building LGM Grid BGS Flexi Swap engine for trade " << id);

    auto lgm = model(id, ccy, expiries, maturity, strikes);

    DLOG("Get engine data");
    Real sy = parseReal(engineParameter("sy"));
    Size ny = parseInteger(engineParameter("ny"));
    Real sx = parseReal(engineParameter("sx"));
    Size nx = parseInteger(engineParameter("nx"));
    QuantExt::NumericLgmFlexiSwapEngine::Method method;
    if (engineParameter("method") == "SingleSwaptions")
        method = QuantExt::NumericLgmFlexiSwapEngine::Method::SingleSwaptions;
    else if (engineParameter("method") == "SwaptionArray")
        method = QuantExt::NumericLgmFlexiSwapEngine::Method::SwaptionArray;
    else if (engineParameter("method") == "Automatic")
        method = QuantExt::NumericLgmFlexiSwapEngine::Method::Automatic;
    else {
        QL_FAIL("FlexiSwap engine parameter method (" << engineParameter("method") << ") not recognised");
    }
    Real singleSwaptionThreshold = parseReal(engineParameter("singleSwaptionThreshold"));

    Handle<Quote> minCprMult(QuantLib::ext::make_shared<SimpleQuote>(parseReal(modelParameter("MinCPRMultiplier"))));
    Handle<Quote> maxCprMult(QuantLib::ext::make_shared<SimpleQuote>(parseReal(modelParameter("MaxCPRMultiplier"))));
    Handle<Quote> cpr = market_->cpr(id2, configuration(MarketContext::pricing));
    // use makeCompositeQuote from ql 1.16 onwards...
    Handle<Quote> minCpr(
        QuantLib::ext::make_shared<CompositeQuote<std::multiplies<Real>>>(minCprMult, cpr, std::multiplies<Real>()));
    Handle<Quote> maxCpr(
        QuantLib::ext::make_shared<CompositeQuote<std::multiplies<Real>>>(maxCprMult, cpr, std::multiplies<Real>()));

    // Build engine
    DLOG("Build engine (configuration " << configuration(MarketContext::pricing) << ")");
    Handle<YieldTermStructure> dscCurve = market_->discountCurve(ccy, configuration(MarketContext::pricing));
    return QuantLib::ext::make_shared<QuantExt::NumericLgmBgsFlexiSwapEngine>(
        lgm, sy, ny, sx, nx, minCpr, maxCpr, dscCurve, method, singleSwaptionThreshold);
}

} // namespace data
} // namespace ore
