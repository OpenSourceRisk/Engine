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

#include <ored/portfolio/builders/varianceswap.hpp>
#include <ored/portfolio/scriptedtrade.hpp>
#include <ored/portfolio/varianceswapscripted.hpp>
#include <ored/portfolio/schedule.hpp>
#include <ored/scripting/utilities.hpp>
#include <ored/utilities/to_string.hpp>
#include <ored/portfolio/varianceswap.hpp>

#include <ored/utilities/marketdata.hpp>
#include <ored/utilities/indexparser.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/model/hestonmodelbuilder.hpp>
#include <qle/models/generichestonmodel.hpp>
#include <qle/pricingengines/variancecapfloorfatoneengine.hpp>
#include <qle/pricingengines/varianceswapgeneralreplicationengine.hpp>
#include <qle/pricingengines/varianceswapanalyticalhestonengine.hpp>
#include <qle/termstructures/pricetermstructureadapter.hpp>

namespace ore {
namespace data {

string VarSwapEngineBuilderBase::keyImpl(const string& underlyingName, const Currency& ccy,
                                                const AssetClass& assetClassUnderlying, const MomentType& momentType) {
    return underlyingName + "/" + ccy.code() + "/" + (momentType == MomentType::Variance ? "Variance" : "Volatility");
}

void VarSwapEngineBuilderBase::buildUnderlyingIndexAndProcess(
    const string& underlyingName, const Currency& ccy,
    const AssetClass& assetClassUnderlying,
    QuantLib::ext::shared_ptr<GeneralizedBlackScholesProcess>& gbsp, QuantLib::ext::shared_ptr<Index>& index) {
    if (assetClassUnderlying == AssetClass::EQ) {
        gbsp = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
            market_->equitySpot(underlyingName, configuration(ore::data::MarketContext::pricing)),
            market_->equityDividendCurve(underlyingName, configuration(ore::data::MarketContext::pricing)),
            market_->equityForecastCurve(underlyingName, configuration(ore::data::MarketContext::pricing)),
            market_->equityVol(underlyingName, configuration(ore::data::MarketContext::pricing)));
        index = market_->equityCurve(underlyingName).currentLink();
    } else if (assetClassUnderlying == AssetClass::FX) {
        const auto fxIndex = parseFxIndex("FX-" + underlyingName);
        const string& sourceCurrencyCode = fxIndex->sourceCurrency().code();
        const string& targetCurrencyCode = fxIndex->targetCurrency().code();
        const string& ccyPairCode = sourceCurrencyCode + targetCurrencyCode;
        gbsp = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
            market_->fxSpot(ccyPairCode, configuration(ore::data::MarketContext::pricing)),
            market_->discountCurve(targetCurrencyCode, configuration(ore::data::MarketContext::pricing)),
            market_->discountCurve(sourceCurrencyCode, configuration(ore::data::MarketContext::pricing)),
            market_->fxVol(ccyPairCode, configuration(ore::data::MarketContext::pricing)));

        index = buildFxIndex("FX-" + underlyingName, targetCurrencyCode, sourceCurrencyCode, market_,
                             configuration(MarketContext::pricing));
    } else if (assetClassUnderlying == AssetClass::COM) {
        Handle<BlackVolTermStructure> vol =
            market_->commodityVolatility(underlyingName, configuration(ore::data::MarketContext::pricing));
        Handle<QuantExt::PriceTermStructure> priceCurve =
            market_->commodityPriceCurve(underlyingName, configuration(ore::data::MarketContext::pricing));
        Handle<Quote> commoditySpot(QuantLib::ext::make_shared<QuantExt::DerivedPriceQuote>(priceCurve));
        Handle<YieldTermStructure> discount =
            market_->discountCurve(ccy.code(), configuration(ore::data::MarketContext::pricing));
        Handle<YieldTermStructure> yield(
            QuantLib::ext::make_shared<QuantExt::PriceTermStructureAdapter>(*priceCurve, *discount));
        yield->enableExtrapolation();
        gbsp = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(commoditySpot, yield, discount, vol);
        index = market_->commodityIndex(underlyingName).currentLink();
    } else {
        QL_FAIL("Asset class of " + underlyingName + " not recognized.");
    }
}

Handle<QuantExt::GenericHestonModel>
VarSwapEngineBuilderBase::buildHestonModel(const string& underlyingName,
                                           const QuantLib::ext::shared_ptr<GeneralizedBlackScholesProcess>& gbsp) {

    // calibration configuration, default value copied from HestonModelBuilder
    std::vector<Period> calibrationExpiries =
        parseListOfValues<Period>(modelParameter("CalibrationExpiries", {}, false, "3M,6M,1Y,2Y,3Y,5Y"), &parsePeriod);
    std::vector<Real> calibrationMoneyness =
        parseListOfValues<Real>(modelParameter("CalibrationMoneyness", {}, false, "-2.0,-1.0,0.0,1.0,2.0"), &parseReal);
    std::vector<Period> calibrationVarianceTerms = parseListOfValues<Period>(
        modelParameter("CalibrationVarianceTerms", {}, false, "1M,3M,6M,1Y,2Y,3Y"), &parsePeriod);
    std::vector<Real> initialValues =
        parseListOfValues<Real>(modelParameter("InitialValues", {}, false, "0.04,1.0,0.5,-0.5,0.04"), &parseReal);
    std::vector<bool> fixedValues =
        parseListOfValues<bool>(modelParameter("FixedValues", {}, false, "false,false,false,false,false"), &parseBool);
    std::string calibrationMethod = modelParameter("CalibrationMethod", {}, false, "ConstantBestFit");
    std::vector<Real> maximumInitialValues =
        parseListOfValues<Real>(modelParameter("MaximumInitialValues", {}, false, "0.1,20.0,3.0,0.9,0.1"), &parseReal);
    Real relaxedFellerConstraint = parseReal(modelParameter("RelaxedFellerConstraint", {}, false, "1.0"));
    Size maxCalibrationAttempts =
        static_cast<Size>(parseInteger(modelParameter("MaxCalibrationAttempts", {}, false, "50")));
    Real earlyExitThreshold = parseReal(modelParameter("EarlyExitThreshold", {}, false, "0.005"));
    Real maxAcceptableError = parseReal(modelParameter("MaxAcceptableError", {}, false, "0.05"));
    std::string referenceCalibrationGrid = modelParameter("ReferenceCalibrationGrid", {}, false, "");

    auto hestonBuilder = QuantLib::ext::make_shared<HestonModelBuilder>(
        underlyingName, gbsp->riskFreeRate(), gbsp, std::set<Date>(), std::set<Date>(), Size(1), calibrationExpiries,
        calibrationMoneyness, calibrationVarianceTerms, initialValues, fixedValues, calibrationMethod,
        maximumInitialValues, relaxedFellerConstraint, maxCalibrationAttempts, earlyExitThreshold, maxAcceptableError,
        HestonProcess::QuadraticExponential, referenceCalibrationGrid);

    engineFactory()->modelBuilders().insert(std::make_pair(underlyingName, hestonBuilder));

    Handle<AssetModelWrapper> wrapper = hestonBuilder->model();
    QL_REQUIRE(!wrapper.empty() && !wrapper->genericHestonModels().empty(),
               "VarSwapEngineBuilderBase: no calibrated Heston model produced for " << underlyingName);
    return Handle<QuantExt::GenericHestonModel>(wrapper->genericHestonModels().front());
}

QuantLib::ext::shared_ptr<PricingEngine>
VarSwapReplicationEngineBuilder::engineImpl(const string& underlyingName, const Currency& ccy,
                                            const AssetClass& assetClassUnderlying, const MomentType& momentType) {
    QuantLib::ext::shared_ptr<GeneralizedBlackScholesProcess> gbsp;
    QuantLib::ext::shared_ptr<Index> index;
    buildUnderlyingIndexAndProcess(underlyingName, ccy, assetClassUnderlying, gbsp, index);

    QuantExt::GeneralisedReplicatingVarianceSwapEngine::VarSwapSettings settings;

    std::string schemeStr = engineParameter("Scheme", {}, false, "GaussLobatto");
    std::string boundsStr = engineParameter("Bounds", {}, false, "PriceThreshold");

    if (schemeStr == "GaussLobatto")
        settings.scheme = QuantExt::GeneralisedReplicatingVarianceSwapEngine::VarSwapSettings::Scheme::GaussLobatto;
    else if (schemeStr == "Segment")
        settings.scheme = QuantExt::GeneralisedReplicatingVarianceSwapEngine::VarSwapSettings::Scheme::Segment;
    else {
        QL_FAIL("invalid var swap pricing engine parameter Scheme (" << schemeStr
                                                                     << "), expected GaussLobatto, Segment");
    }

    if (boundsStr == "Fixed")
        settings.bounds = QuantExt::GeneralisedReplicatingVarianceSwapEngine::VarSwapSettings::Bounds::Fixed;
    else if (boundsStr == "PriceThreshold")
        settings.bounds = QuantExt::GeneralisedReplicatingVarianceSwapEngine::VarSwapSettings::Bounds::PriceThreshold;
    else {
        QL_FAIL("invalid var swap pricing engine parameter Bounds (" << boundsStr
                                                                     << "), expected Fixed, PriceThreshold");
    }

    settings.accuracy = parseReal(engineParameter("Accuracy", {}, false, "1E-5"));
    settings.maxIterations = parseInteger(engineParameter("MaxIterations", {}, false, "1000"));
    settings.steps = parseInteger(engineParameter("Steps", {}, false, "100"));
    settings.priceThreshold = parseReal(engineParameter("PriceThreshold", {}, false, "1E-10"));
    settings.maxPriceThresholdSteps = parseInteger(engineParameter("MaxPriceThresholdSteps", {}, false, "100"));
    settings.priceThresholdStep = parseReal(engineParameter("PriceThresholdStep", {}, false, "0.1"));
    settings.fixedMinStdDevs = parseReal(engineParameter("FixedMinStdDevs", {}, false, "-5.0"));
    settings.fixedMaxStdDevs = parseReal(engineParameter("FixedMaxStdDevs", {}, false, "5.0"));

    bool staticTodaysSpot = false;
    if (auto it = globalParameters_.find("RunType"); it != globalParameters_.end() && it->second != "Exposure") {
        staticTodaysSpot = parseBool(modelParameter("StaticTodaysSpot", {}, false, "false"));
    }
    return QuantLib::ext::make_shared<QuantExt::GeneralisedReplicatingVarianceSwapEngine>(
        index, gbsp, market_->discountCurve(ccy.code(), configuration(ore::data::MarketContext::pricing)), settings,
        staticTodaysSpot, generateAdditionalResults(), momentType == MomentType::Variance);

}

QuantLib::ext::shared_ptr<PricingEngine> VarSwapHestonEngineBuilder::engineImpl(const string& underlyingName,
                                                                                const Currency& ccy,
                                                                                const AssetClass& assetClassUnderlying,
                                                                                const MomentType& momentType) {
    QuantLib::ext::shared_ptr<GeneralizedBlackScholesProcess> gbsp;
    QuantLib::ext::shared_ptr<Index> index;
    buildUnderlyingIndexAndProcess(underlyingName, ccy, assetClassUnderlying, gbsp, index);

    Handle<YieldTermStructure> discountCurve =
        market_->discountCurve(ccy.code(), configuration(ore::data::MarketContext::pricing));

    // calibration configuration, default value copied from HestonModelBuilder
    std::vector<Period> calibrationExpiries =
        parseListOfValues<Period>(modelParameter("CalibrationExpiries", {}, false, "3M,6M,1Y,2Y,3Y,5Y"), &parsePeriod);
    std::vector<Real> calibrationMoneyness =
        parseListOfValues<Real>(modelParameter("CalibrationMoneyness", {}, false, "-2.0,-1.0,0.0,1.0,2.0"), &parseReal);
    std::vector<Period> calibrationVarianceTerms = parseListOfValues<Period>(
        modelParameter("CalibrationVarianceTerms", {}, false, "1M,3M,6M,1Y,2Y,3Y"), &parsePeriod);
    std::vector<Real> initialValues =
        parseListOfValues<Real>(modelParameter("InitialValues", {}, false, "0.04,1.0,0.5,-0.5,0.04"), &parseReal);
    std::vector<bool> fixedValues =
        parseListOfValues<bool>(modelParameter("FixedValues", {}, false, "false,false,false,false,false"), &parseBool);
    std::string calibrationMethod = modelParameter("CalibrationMethod", {}, false, "ConstantBestFit");
    std::vector<Real> maximumInitialValues =
        parseListOfValues<Real>(modelParameter("MaximumInitialValues", {}, false, "0.1,20.0,3.0,0.9,0.1"), &parseReal);
    Real relaxedFellerConstraint = parseReal(modelParameter("RelaxedFellerConstraint", {}, false, "1.0"));
    Size maxCalibrationAttempts =
        static_cast<Size>(parseInteger(modelParameter("MaxCalibrationAttempts", {}, false, "50")));
    Real earlyExitThreshold = parseReal(modelParameter("EarlyExitThreshold", {}, false, "0.005"));
    Real maxAcceptableError = parseReal(modelParameter("MaxAcceptableError", {}, false, "0.05"));
    std::string referenceCalibrationGrid = modelParameter("ReferenceCalibrationGrid", {}, false, "");

    auto hestonBuilder = QuantLib::ext::make_shared<HestonModelBuilder>(
        underlyingName, gbsp->riskFreeRate(), gbsp, std::set<Date>(), std::set<Date>(), Size(1), calibrationExpiries,
        calibrationMoneyness, calibrationVarianceTerms, initialValues, fixedValues, calibrationMethod,
        maximumInitialValues, relaxedFellerConstraint, maxCalibrationAttempts, earlyExitThreshold, maxAcceptableError,
        HestonProcess::QuadraticExponential, referenceCalibrationGrid);

    engineFactory()->modelBuilders().insert(std::make_pair(underlyingName, hestonBuilder));

    Handle<AssetModelWrapper> wrapper = hestonBuilder->model();
    QL_REQUIRE(!wrapper.empty() && !wrapper->genericHestonModels().empty(),
               "VarSwapHestonEngineBuilder: no calibrated Heston model produced for " << underlyingName);
    Handle<QuantExt::GenericHestonModel> genericHestonModel(wrapper->genericHestonModels().front());

    bool staticTodaysSpot = false;
    if (auto it = globalParameters_.find("RunType"); it != globalParameters_.end() && it->second != "Exposure") {
        staticTodaysSpot = parseBool(modelParameter("StaticTodaysSpot", {}, false, "false"));
    }
    return QuantLib::ext::make_shared<QuantExt::AnalyticalHestonVarianceSwapEngine>(
        index, genericHestonModel, discountCurve, staticTodaysSpot, generateAdditionalResults(),
        momentType == MomentType::Variance);
}

QuantLib::ext::shared_ptr<PricingEngine>
VarCapFloorFatoneEngineBuilder::engineImpl(const string& underlyingName, const Currency& ccy,
                                           const AssetClass& assetClassUnderlying, const MomentType& momentType) {
    QL_REQUIRE(momentType == MomentType::Variance,
               "VarCapFloorFatoneEngineBuilder: only MomentType Variance is supported for " << underlyingName);

    QuantLib::ext::shared_ptr<GeneralizedBlackScholesProcess> gbsp;
    QuantLib::ext::shared_ptr<Index> index;
    buildUnderlyingIndexAndProcess(underlyingName, ccy, assetClassUnderlying, gbsp, index);

    Handle<YieldTermStructure> discountCurve =
        market_->discountCurve(ccy.code(), configuration(ore::data::MarketContext::pricing));
    Handle<QuantExt::GenericHestonModel> genericHestonModel = buildHestonModel(underlyingName, gbsp);

    // numerical settings of the Fourier inversion, defaults from VarCapFloorSettings
    QuantExt::SemiAnalyticalVarianceCapFloorFatoneEngine::VarCapFloorSettings settings;
    settings.integrationAccuracy = parseReal(engineParameter("IntegrationAccuracy", {}, false, "1E-8"));
    settings.maxEvaluations = static_cast<Size>(parseInteger(engineParameter("MaxEvaluations", {}, false, "100000")));
    settings.initialUpperBound = parseReal(engineParameter("InitialUpperBound", {}, false, "200.0"));
    settings.maxUpperBound = parseReal(engineParameter("MaxUpperBound", {}, false, "1E4"));
    settings.tailTolerance = parseReal(engineParameter("TailTolerance", {}, false, "1E-10"));

    bool staticTodaysSpot = false;
    if (auto it = globalParameters_.find("RunType"); it != globalParameters_.end() && it->second != "Exposure") {
        staticTodaysSpot = parseBool(modelParameter("StaticTodaysSpot", {}, false, "false"));
    }

    return QuantLib::ext::make_shared<QuantExt::SemiAnalyticalVarianceCapFloorFatoneEngine>(
        index, genericHestonModel, discountCurve, settings, staticTodaysSpot, generateAdditionalResults(),
        momentType == MomentType::Variance);
}

QuantLib::ext::shared_ptr<ore::data::Trade> VarSwapScriptedEngineBuilder::build(const Trade* trade,
                                    const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {
    auto varianceSwap = dynamic_cast<const VarSwap*>(trade);
    QL_REQUIRE(
        varianceSwap != nullptr,
        "VarSwapScriptedEngineBuilder: internal error, could not cast to ore::data::VarSwap. Contact dev."
    );

    auto varianceSwapScriptTrade = QuantLib::ext::make_shared<VarianceSwapScripted>(
        varianceSwap->startDate(), varianceSwap->endDate(), varianceSwap->currency(),
        varianceSwap->notional(), varianceSwap->calendar(), varianceSwap->underlying(),
        varianceSwap->longShort(), varianceSwap->strike(), varianceSwap->momentType(),
        varianceSwap->cap(), varianceSwap->floor(), varianceSwap->nakedOption(),
        varianceSwap->premium()
    );

    varianceSwapScriptTrade->build(engineFactory);
    return varianceSwapScriptTrade;
}

} // namespace data
} // namespace ore
