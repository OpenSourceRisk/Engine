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
#include <ored/model/camcorrelationsfromindexcorrelations.hpp>
#include <ored/model/crossassetmodelbuilder.hpp>
#include <ored/model/irlgmdata.hpp>
#include <ored/model/lgmbuilder.hpp>
#include <ored/portfolio/builders/swaption.hpp>
#include <ored/scripting/engines/amccgmultilegoptionengine.hpp>
#include <ored/scripting/models/gaussiancamcg.hpp>
#include <ored/utilities/dategrid.hpp>
#include <ored/utilities/dependencies.hpp>
#include <ored/utilities/marketdata.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/to_string.hpp>

#include <qle/methods/multipathgeneratorbase.hpp>
#include <qle/models/projectedcrossassetmodel.hpp>
#include <qle/pricingengines/blackmultilegoptionengine.hpp>
#include <qle/pricingengines/mcmultilegoptionengine.hpp>
#include <qle/pricingengines/numericlgmmultilegoptionengine.hpp>

#include <ql/methods/montecarlo/lsmbasissystem.hpp>
#include <ql/termstructures/yield/zerospreadedtermstructure.hpp>

#include <set>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;
using namespace ore::data;

namespace {

Handle<CrossAssetModel> convertToCam(const CamOrLgmModel& model) {
    if (std::holds_alternative<QuantLib::Handle<QuantExt::LGM>>(model)) {
        return Handle<CrossAssetModel>(QuantLib::ext::make_shared<CrossAssetModel>(
            std::vector<QuantLib::ext::shared_ptr<IrModel>>(1, *std::get<QuantLib::Handle<QuantExt::LGM>>(model)),
            std::vector<QuantLib::ext::shared_ptr<FxBsParametrization>>()));
    } else if (std::holds_alternative<Handle<CrossAssetModel>>(model)) {
        return std::get<Handle<CrossAssetModel>>(model);
    } else {
        QL_FAIL("convertToCam: can not convert variant to cam (internal error)");
    }
}

QuantLib::ext::shared_ptr<PricingEngine>
buildMcEngine(const CamOrLgmModel& model, const std::vector<Handle<YieldTermStructure>>& discountCurves,
              const std::vector<Size>& externalModelIndices, const std::vector<QuantLib::Date>& simulationDates,
              const std::vector<QuantLib::Date>& stickyCloseOutDates, const EngineBuilder* builder,
              const bool generateAdditionalResults) {
    return QuantLib::ext::make_shared<QuantExt::McMultiLegOptionEngine>(
        convertToCam(model),
        parseSequenceType(builder->engineParameter("Training.Sequence", {}, false, "SobolBrownianBridge")),
        parseSequenceType(builder->engineParameter("Pricing.Sequence", {}, false, "SobolBrownianBridge")),
        parseInteger(builder->engineParameter("Training.Samples", {}, true, std::string())),
        parseInteger(builder->engineParameter("Pricing.Samples", {}, false, "0")),
        parseInteger(builder->engineParameter("Training.Seed", {}, true, std::string())),
        parseInteger(builder->engineParameter("Pricing.Seed", {}, false, "42")),
        parseInteger(builder->engineParameter("Training.BasisFunctionOrder", {}, true, std::string())),
        parsePolynomType(builder->engineParameter("Training.BasisFunction", {}, true, std::string())),
        parseSobolBrownianGeneratorOrdering(builder->engineParameter("BrownianBridgeOrdering", {}, false, "Steps")),
        parseSobolRsgDirectionIntegers(builder->engineParameter("SobolDirectionIntegers", {}, false, "JoeKuoD7")),
        discountCurves, simulationDates, stickyCloseOutDates, externalModelIndices,
        parseBool(builder->engineParameter("MinObsDate", {}, false, "true")),
        parseRegressorModel(builder->engineParameter("RegressorModel", {}, false, "Simple")),
        parseRealOrNull(builder->engineParameter("RegressionVarianceCutoff", {}, false, std::string())),
        parseBool(builder->engineParameter("RecalibrateOnStickyCloseOutDates", {}, false, "false")),
        parseBool(builder->engineParameter("ReevaluateExerciseInStickyRun", {}, false, "false")),
        parseInteger(builder->engineParameter("CashflowGeneration.OnCpnMaxSimTimes", {}, false, "1")),
        parsePeriod(builder->engineParameter("CashflowGeneration.OnCpnAddSimTimesCutoff", {}, false, "0D")),
        parseInteger(builder->engineParameter("Regression.MaxSimTimesIR", {}, false, "0")),
        parseInteger(builder->engineParameter("Regression.MaxSimTimesFX", {}, false, "0")),
        parseInteger(builder->engineParameter("Regression.MaxSimTimesEQ", {}, false, "0")),
        parseVarGroupMode(builder->engineParameter("Regression.VarGroupMode", {}, false, "Global")),
        parseMarketPriceOfRiskMode(
            builder->engineParameter("Regression.MarketPriceOfRiskMode", {}, false, "NumeraireChange")),
        generateAdditionalResults);
}

QuantLib::ext::shared_ptr<PricingEngine> buildMcCgEngine(
    const std::string& id, const CamOrLgmModel& model, const std::vector<std::string>& currencies,
    const std::vector<Handle<YieldTermStructure>>& discountCurves, const std::vector<Handle<Quote>>& fxSpots,
    const std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<InterestRateIndex>>>& irIndices,
    const std::vector<std::string> indices, const std::vector<std::string> indexCurrencies,
    const std::set<Date> simulationDates, const EngineBuilder* builder, const bool generateAdditionalResults) {

    Model::Params mcParams;
    mcParams.seed = parseReal(builder->engineParameter("Training.Seed", {}, true));
    mcParams.sequenceType =
        parseSequenceType(builder->engineParameter("Training.Sequence", {}, false, "SobolBrownianBridge"));
    mcParams.regressionOrder =
        parseInteger(builder->engineParameter("Training.BasisFunctionOrder", {}, true, std::string()));
    mcParams.polynomType =
        parsePolynomType(builder->engineParameter("Training.BasisFunction", {}, true, std::string()));
    mcParams.sobolOrdering =
        parseSobolBrownianGeneratorOrdering(builder->engineParameter("BrownianBridgeOrdering", {}, false, "Steps"));
    mcParams.sobolDirectionIntegers =
        parseSobolRsgDirectionIntegers(builder->engineParameter("SobolDirectionIntegers", {}, false, "JoeKuoD7"));
    mcParams.regressionVarianceCutoff =
        parseRealOrNull(builder->engineParameter("RegressionVarianceCutoff", {}, false, std::string()));

    auto camCg = QuantLib::ext::make_shared<GaussianCamCG>(
        convertToCam(model), parseInteger(builder->engineParameter("Training.Samples", {}, true, std::string())),
        currencies, discountCurves, fxSpots, irIndices,
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<ZeroInflationIndex>>>{}, indices, indexCurrencies,
        simulationDates, builder->engineFactory()->iborFallbackConfig(), std::vector<std::string>{},
        std::vector<Date>{}, parseInteger(builder->engineParameter("TimeStepsPerYear", {}, true)));

    auto rt = builder->globalParameters().find("RunType");
    std::string runType = rt != builder->globalParameters().end() ? rt->second : "<<no run type set>>";
    bool useCachedSensis = parseBool(builder->engineParameter("UseAD", {}, true)) && (runType == "SensitivityDelta");

    return QuantLib::ext::make_shared<AmcCgMultiLegOptionEngine>(
        camCg, mcParams, parseReal(builder->engineParameter("IndicatorSmoothingForValues", {}, false, "0.0")),
        parseReal(builder->engineParameter("IndicatorSmoothingForDerivatives", {}, false, "0.0")),
        parseReal(builder->engineParameter("SqrtSmoothingForDerivatives", {}, false, "0.0")), useCachedSensis, false,
        true, id, generateAdditionalResults);
}

} // namespace

namespace ore {
namespace data {

bool SwaptionEngineBuilder::instrumentIsHandled(const QuantExt::MultiLegOption& s,
                                                std::vector<std::string>& messages) const {
    return true;
}

QuantExt::CrossAssetModel::Discretization SwaptionEngineBuilder::discretization() const {
    return QuantExt::CrossAssetModel::Discretization::Exact;
}

string SwaptionEngineBuilder::keyImpl(const string& id, const std::vector<string>& keys, const std::vector<Date>& dates,
                                      const std::vector<Date>& maturities,
                                      const std::vector<std::vector<Real>>& strikes,
                                      const std::vector<std::vector<Real>>& fxStrikes, const bool isAmerican,
                                      const std::string& discountCurve, const std::string& securitySpread,
                                      const CamOrLgmModel&) {
    if (idBasedKey_)
        return id;
    return boost::algorithm::join(keys, "_") + "_" + (isAmerican ? "1" : "0") + "_" + discountCurve + "_" +
           securitySpread;
}

QuantLib::ext::shared_ptr<PricingEngine> EuropeanSwaptionEngineBuilder::engineImpl(
    const string& id, const std::vector<string>& keys, const std::vector<Date>& dates,
    const std::vector<Date>& maturities, const std::vector<std::vector<Real>>& strikes,
    const std::vector<std::vector<Real>>& fxStrikes, const bool isAmerican, const std::string& discountCurve,
    const std::string& securitySpread, const CamOrLgmModel&) {
    DLOG("Building Black Swaption engine for trade " << id);
    QL_REQUIRE(keys.size() == 1, "EuropeanSwaptionEngineBuilder::engingImpl(): multiple ccys are not supported.");
    QuantLib::ext::shared_ptr<IborIndex> index;
    string ccyCode = tryParseIborIndex(keys.front(), index) ? index->currency().code() : keys.front();
    Handle<YieldTermStructure> yts =
        discountCurve.empty() ? market_->discountCurve(ccyCode, configuration(MarketContext::pricing))
                              : indexOrYieldCurve(market_, discountCurve, configuration(MarketContext::pricing));
    if (!securitySpread.empty())
        yts = Handle<YieldTermStructure>(QuantLib::ext::make_shared<ZeroSpreadedTermStructure>(
            yts, market_->securitySpread(securitySpread, configuration(MarketContext::pricing))));
    Handle<SwaptionVolatilityStructure> svts =
        market_->swaptionVol(keys.front(), configuration(MarketContext::pricing));
    return QuantLib::ext::make_shared<BlackMultiLegOptionEngine>(yts, svts, generateAdditionalResults());
}

bool EuropeanSwaptionEngineBuilder::instrumentIsHandled(const QuantExt::MultiLegOption& s,
                                                        std::vector<std::string>& messages) const {
    return BlackMultiLegOptionEngine::instrumentIsHandled(s, messages);
}

QuantLib::ext::shared_ptr<PricingEngine> LGMGridSwaptionEngineBuilder::engineImpl(
    const string& id, const std::vector<string>& keys, const std::vector<Date>& dates,
    const std::vector<Date>& maturities, const std::vector<std::vector<Real>>& strikes,
    const std::vector<std::vector<Real>>& fxStrikes, const bool isAmerican, const std::string& discountCurve,
    const std::string& securitySpread, const CamOrLgmModel& modelOverwrite) {
    DLOG("Building LGM Grid Swaption engine for trade " << id);
    QL_REQUIRE(keys.size() == 1, "LGMGridSwaptionEngineBuilder::engingImpl(): multiple ccys are not supported.");

    auto lgm = std::holds_alternative<std::monostate>(modelOverwrite)
                   ? std::get<Handle<LGM>>(
                         ::model(this, id, keys, dates, maturities, strikes, {}, isAmerican, discretization()))
                   : std::get<Handle<LGM>>(modelOverwrite);

    DLOG("Get engine data");
    Real sy = parseReal(engineParameter("sy"));
    Size ny = parseInteger(engineParameter("ny"));
    Real sx = parseReal(engineParameter("sx"));
    Size nx = parseInteger(engineParameter("nx"));

    QuantLib::ext::shared_ptr<IborIndex> index;
    std::string ccy = tryParseIborIndex(keys.front(), index) ? index->currency().code() : keys.front();
    Handle<YieldTermStructure> yts =
        discountCurve.empty() ? market_->discountCurve(ccy, configuration(MarketContext::pricing))
                              : indexOrYieldCurve(market_, discountCurve, configuration(MarketContext::pricing));
    if (!securitySpread.empty())
        yts = Handle<YieldTermStructure>(QuantLib::ext::make_shared<ZeroSpreadedTermStructure>(
            yts, market_->securitySpread(securitySpread, configuration(MarketContext::pricing))));

    return QuantLib::ext::make_shared<QuantExt::NumericLgmMultiLegOptionEngine>(
        lgm, sy, ny, sx, nx, yts, isAmerican ? parseInteger(modelParameter("ExerciseTimeStepsPerYear")) : 0,
        generateAdditionalResults());
}

bool LGMGridSwaptionEngineBuilder::instrumentIsHandled(const QuantExt::MultiLegOption& s,
                                                       std::vector<std::string>& messages) const {
    return NumericLgmMultiLegOptionEngine::instrumentIsHandled(s, messages);
}

QuantLib::ext::shared_ptr<PricingEngine> LGMFDSwaptionEngineBuilder::engineImpl(
    const string& id, const std::vector<string>& keys, const std::vector<Date>& dates,
    const std::vector<Date>& maturities, const std::vector<std::vector<Real>>& strikes,
    const std::vector<std::vector<Real>>& fxStrikes, const bool isAmerican, const std::string& discountCurve,
    const std::string& securitySpread, const CamOrLgmModel& modelOverwrite) {
    DLOG("Building LGM FD Swaption engine for trade " << id);
    QL_REQUIRE(keys.size() == 1, "LGMFDSwaptionEngineBuilder::engingImpl(): multiple ccys are not supported.");

    auto lgm = std::holds_alternative<std::monostate>(modelOverwrite)
                   ? std::get<Handle<LGM>>(
                         ::model(this, id, keys, dates, maturities, strikes, {}, isAmerican, discretization()))
                   : std::get<Handle<LGM>>(modelOverwrite);

    QuantLib::FdmSchemeDesc scheme = parseFdmSchemeDesc(engineParameter("Scheme"));
    Size stateGridPoints = parseInteger(engineParameter("StateGridPoints"));
    Size timeStepsPerYear = parseInteger(engineParameter("TimeStepsPerYear"));
    Real mesherEpsilon = parseReal(engineParameter("MesherEpsilon"));

    Real maxTime = lgm->termStructure()->timeFromReference(maturities.back());

    QuantLib::ext::shared_ptr<IborIndex> index;
    std::string ccy = tryParseIborIndex(keys.front(), index) ? index->currency().code() : keys.front();
    Handle<YieldTermStructure> yts =
        discountCurve.empty() ? market_->discountCurve(ccy, configuration(MarketContext::pricing))
                              : indexOrYieldCurve(market_, discountCurve, configuration(MarketContext::pricing));
    if (!securitySpread.empty())
        yts = Handle<YieldTermStructure>(QuantLib::ext::make_shared<ZeroSpreadedTermStructure>(
            yts, market_->securitySpread(securitySpread, configuration(MarketContext::pricing))));
    return QuantLib::ext::make_shared<QuantExt::NumericLgmMultiLegOptionEngine>(
        lgm, maxTime, scheme, stateGridPoints, timeStepsPerYear, mesherEpsilon, yts,
        isAmerican ? parseInteger(modelParameter("ExerciseTimeStepsPerYear")) : 0, generateAdditionalResults());
}

bool LGMFDSwaptionEngineBuilder::instrumentIsHandled(const QuantExt::MultiLegOption& s,
                                                     std::vector<std::string>& messages) const {
    return NumericLgmMultiLegOptionEngine::instrumentIsHandled(s, messages);
}

QuantLib::ext::shared_ptr<PricingEngine> CamMCSwaptionEngineBuilder::engineImpl(
    const string& id, const std::vector<string>& keys, const std::vector<Date>& dates,
    const std::vector<Date>& maturities, const std::vector<std::vector<Real>>& strikes,
    const std::vector<std::vector<Real>>& fxStrikes, const bool isAmerican, const std::string& discountCurve,
    const std::string& securitySpread, const CamOrLgmModel& modelOverwrite) {
    DLOG("Building CAM MC Swaption engine for trade " << id);

    std::vector<Handle<YieldTermStructure>> discountCurves;
    for (Size i = 0; i < keys.size(); ++i) {
        QuantLib::ext::shared_ptr<IborIndex> index;
        std::string ccy = tryParseIborIndex(keys[i], index) ? index->currency().code() : keys[i];
        Handle<YieldTermStructure> yts =
            discountCurve.empty() || i > 0
                ? market_->discountCurve(ccy, configuration(MarketContext::pricing))
                : indexOrYieldCurve(market_, discountCurve, configuration(MarketContext::pricing));
        if (!securitySpread.empty())
            yts = Handle<YieldTermStructure>(QuantLib::ext::make_shared<ZeroSpreadedTermStructure>(
                yts, market_->securitySpread(securitySpread, configuration(MarketContext::pricing))));
        discountCurves.push_back(yts);
    }

    return buildMcEngine(
        std::holds_alternative<std::monostate>(modelOverwrite)
            ? ::model(this, id, keys, dates, maturities, strikes, fxStrikes, isAmerican, discretization())
            : modelOverwrite,
        discountCurves, std::vector<Size>(), {}, {}, this, generateAdditionalResults());
}

QuantLib::ext::shared_ptr<PricingEngine>
AmcSwaptionEngineBuilder::engineImpl(const string& id, const std::vector<string>& keys, const std::vector<Date>& dates,
                                     const std::vector<Date>& maturities, const std::vector<std::vector<Real>>& strikes,
                                     const std::vector<std::vector<Real>>& fxStrikes, const bool isAmerican,
                                     const std::string& discountCurve, const std::string& securitySpread,
                                     const CamOrLgmModel&) {
    DLOG("Building AMC Swaption engine for trade " << id << " from external CAM");

    std::vector<std::string> currencies;
    for (Size i = 0; i < keys.size(); ++i) {
        QuantLib::ext::shared_ptr<IborIndex> index;
        std::string ccy = tryParseIborIndex(keys[i], index) ? index->currency().code() : keys[i];
        currencies.push_back(ccy);
    }

    bool needBaseCcy = currencies.size() > 1;

    std::set<std::pair<CrossAssetModel::AssetType, Size>> selectedComponents;
    if (needBaseCcy) {
        selectedComponents.insert(std::make_pair(CrossAssetModel::AssetType::IR, 0));
    }
    for (auto const& c : currencies) {
        Size ccyIdx = cam_->ccyIndex(parseCurrency(c));
        if (ccyIdx != 0 || !needBaseCcy)
            selectedComponents.insert(std::make_pair(CrossAssetModel::AssetType::IR, ccyIdx));
        if (needBaseCcy && ccyIdx > 0)
            selectedComponents.insert(std::make_pair(CrossAssetModel::AssetType::FX, ccyIdx - 1));
    }
    std::vector<Size> externalModelIndices;
    Handle<CrossAssetModel> model(getProjectedCrossAssetModel(cam_, selectedComponents, externalModelIndices));

    return buildMcEngine(model, {}, externalModelIndices, simulationDates_, stickyCloseOutDates_, this,
                         generateAdditionalResults());
}

QuantExt::CrossAssetModel::Discretization CamMCCgSwaptionEngineBuilder::discretization() const {
    return QuantExt::CrossAssetModel::Discretization::Euler;
}

QuantLib::ext::shared_ptr<PricingEngine> CamMCCgSwaptionEngineBuilder::engineImpl(
    const string& id, const std::vector<string>& keys, const std::vector<Date>& dates,
    const std::vector<Date>& maturities, const std::vector<std::vector<Real>>& strikes,
    const std::vector<std::vector<Real>>& fxStrikes, const bool isAmerican, const std::string& discountCurve,
    const std::string& securitySpread, const CamOrLgmModel& modelOverwrite) {
    DLOG("Building CAM MCCG Swaption engine for trade " << id);

    std::vector<std::string> currencies;
    std::vector<Handle<YieldTermStructure>> discountCurves;
    std::vector<Handle<Quote>> fxSpots;
    std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<InterestRateIndex>>> irIndices;
    std::vector<std::string> indices, indexCurrencies;

    for (Size i = 0; i < keys.size(); ++i) {

        QuantLib::ext::shared_ptr<IborIndex> index;
        std::string ccy = tryParseIborIndex(keys[i], index) ? index->currency().code() : keys[i];
        currencies.push_back(ccy);

        if(index) {
            // FIXME if more than one index is required per currency, the gaussian cam cg will fail
            irIndices.push_back(
                std::make_pair(keys[i], *market_->iborIndex(keys[i], configuration(MarketContext::pricing))));
        }

        Handle<YieldTermStructure> yts =
            discountCurve.empty() || i > 0
                ? market_->discountCurve(ccy, configuration(MarketContext::pricing))
                : indexOrYieldCurve(market_, discountCurve, configuration(MarketContext::pricing));
        if (!securitySpread.empty())
            yts = Handle<YieldTermStructure>(QuantLib::ext::make_shared<ZeroSpreadedTermStructure>(
                yts, market_->securitySpread(securitySpread, configuration(MarketContext::pricing))));
        discountCurves.push_back(yts);

        if (i > 0) {
            fxSpots.push_back(market_->fxRate(ccy + currencies.front(), configuration(MarketContext::pricing)));
            indices.push_back("FX-GENERIC-" + currencies[i] + "-" + currencies[0]);
            indexCurrencies.push_back(currencies[i]);
        }
    }

    std::set<Date> simulationDates;
    Date maxDate = *std::max_element(maturities.begin(), maturities.end());
    Date d = market_->asofDate();
    do {
        d += Period(1, TimeUnit::Months);
        simulationDates.insert(d);
    } while (d < maxDate);

    return buildMcCgEngine(
        id,
        std::holds_alternative<std::monostate>(modelOverwrite)
            ? ::model(this, id, keys, dates, maturities, strikes, fxStrikes, isAmerican, discretization())
            : modelOverwrite,
        currencies, discountCurves, fxSpots, irIndices, indices, indexCurrencies, simulationDates, this,
        generateAdditionalResults());
}

QuantExt::CrossAssetModel::Discretization AmcCgSwaptionEngineBuilder::discretization() const {
    return QuantExt::CrossAssetModel::Discretization::Euler;
}

QuantLib::ext::shared_ptr<PricingEngine> AmcCgSwaptionEngineBuilder::engineImpl(
    const string& id, const std::vector<string>& keys, const std::vector<Date>& dates,
    const std::vector<Date>& maturities, const std::vector<std::vector<Real>>& strikes,
    const std::vector<std::vector<Real>>& fxStrikes, const bool isAmerican, const std::string& discountCurve,
    const std::string& securitySpread, const CamOrLgmModel&) {
    DLOG("Building AMC-CG Swaption engine for trade " << id << " from external CAM");
    QL_REQUIRE(keys.size() == 1, "AmcCgSwapptionEngineBuilder::engingImpl(): multiple ccys are not supported. TODO.");
    QL_REQUIRE(modelCg_ != nullptr, "AmcCgSwapEngineBuilder::engineImpl: modelcg is null");
    return QuantLib::ext::make_shared<AmcCgMultiLegOptionEngine>(
        modelCg_, simulationDates_, parseBool(engineParameter("ReevaluateExerciseInStickyRun", {}, false, "false")));
}

CamOrLgmModel model(const EngineBuilder* builder, const string& id, const std::vector<string>& keys,
                    const std::vector<Date>& expiries, const std::vector<Date>& maturities,
                    const std::vector<std::vector<Real>>& strikes, const std::vector<std::vector<Real>>& fxStrikes,
                    const bool isAmerican, QuantExt::CrossAssetModel::Discretization discretization) {

    // check inputs

    QL_REQUIRE(strikes.size() == keys.size(),
               "model(): strikes (" << strikes.size() << "), keys (" << keys.size() << ") mismatch.");
    QL_REQUIRE(fxStrikes.size() == keys.size() - 1, "model(): fxStrikes ("
                                                        << fxStrikes.size() << "), keys (" << keys.size()
                                                        << ") mismatch.");
    QL_REQUIRE(expiries.size() == maturities.size(), "model(): expiries ("
                                                         << expiries.size() << "), maturities (" << maturities.size()
                                                         << ") mismatch.");
    for (Size i = 0; i < keys.size(); ++i) {
        QL_REQUIRE(expiries.size() == strikes[i].size(), "model(): expiries ("
                                                             << expiries.size() << "), strikes[" << i << "] ("
                                                             << maturities.size() << ") mismatch.");
    }
    for (Size i = 0; i < keys.size() - 1; ++i) {
        QL_REQUIRE(expiries.size() == fxStrikes[i].size(), "model(): expiries ("
                                                               << expiries.size() << "), fxStrikes[" << i << "] ("
                                                               << maturities.size() << ") mismatch.");
    }

    // read some model parameters

    auto calibration = parseCalibrationType(builder->modelParameter("Calibration"));
    auto calibrationStrategy = parseCalibrationStrategy(builder->modelParameter("CalibrationStrategy"));
    bool continueOnCalibrationError = builder->globalParameters().count("ContinueOnCalibrationError") > 0 &&
                                      parseBool(builder->globalParameters().at("ContinueOnCalibrationError"));

    auto fxCalibration = parseCalibrationType(builder->modelParameter("FxCalibration", {}, false, "Bootstrap"));
    QL_REQUIRE(fxCalibration == CalibrationType::None || fxCalibration == CalibrationType::Bootstrap,
               "Unsupported FxCalibration (" << fxCalibration << ")");

    Real tolerance = parseReal(builder->modelParameter("Tolerance"));
    auto reversionType = parseReversionType(builder->modelParameter("ReversionType"));
    auto volatilityType = parseVolatilityType(builder->modelParameter("VolatilityType"));
    auto floatSpreadMapping =
        parseFloatSpreadMapping(builder->modelParameter("FloatSpreadMapping", {}, false, "proRata"));
    bool allowModelFallbacks = builder->globalParameters().count("AllowModelFallbacks") > 0 &&
                               parseBool(builder->globalParameters().at("AllowModelFallbacks"));
    Real maxAtmStdDev = parseReal(builder->modelParameter("MaxAtmStdDev", {}, false, "3.0"));

    // required for american options to set up calibration basket
    std::string referenceCalibrationGrid = builder->modelParameter("ReferenceCalibrationGrid", {}, isAmerican, "");

    // check for allowed calibration / bermudan strategy settings
    std::vector<std::pair<CalibrationType, CalibrationStrategy>> validCalPairs = {
        {CalibrationType::None, CalibrationStrategy::None},
        {CalibrationType::Bootstrap, CalibrationStrategy::CoterminalATM},
        {CalibrationType::Bootstrap, CalibrationStrategy::DeltaGammaAdjusted},
        {CalibrationType::Bootstrap, CalibrationStrategy::CoterminalDealStrike},
        {CalibrationType::BestFit, CalibrationStrategy::CoterminalATM},
        {CalibrationType::BestFit, CalibrationStrategy::CoterminalDealStrike}};

    QL_REQUIRE(std::find(validCalPairs.begin(), validCalPairs.end(),
                         std::make_pair(calibration, calibrationStrategy)) != validCalPairs.end(),
               "Calibration (" << calibration << ") and CalibrationStrategy (" << calibrationStrategy
                               << ") are not allowed in this combination");

    // compute horizon shift

    Real shiftHorizon = parseReal(builder->modelParameter("ShiftHorizon", {}, false, "0.5"));
    Date today = Settings::instance().evaluationDate();
    shiftHorizon = ActualActual(ActualActual::ISDA).yearFraction(today, maturities.back()) * shiftHorizon;

    // option expires, maturities (ir, fx)

    std::vector<Date> effExpiries;
    std::vector<Date> effMaturities;
    if (!isAmerican) {
        effExpiries = expiries;
        effMaturities = maturities;
    } else {
        QL_REQUIRE(expiries.size() == 1 || expiries.size() == 2,
                   "LGMBermudanAmericanSwaptionEngineBuilder::model(): expected 1 or 2 expiries for exercise "
                   "style 'American', got "
                       << expiries.size() << " expiries");
        // keep one calibration instrument per reference grid interval
        DateGrid grid(referenceCalibrationGrid);
        std::copy_if(
            grid.dates().begin(), grid.dates().end(), std::back_inserter(effExpiries),
            [&expiries](const Date& d) { return d >= expiries[0] && (expiries.size() == 1 || d < expiries[1]); });

        effMaturities.resize(effExpiries.size(), maturities.back());
    }

    vector<string> expiryDates, termDates;
    for (Size i = 0; i < effExpiries.size(); ++i) {
        expiryDates.push_back(to_string(effExpiries[i]));
        termDates.push_back(to_string(effMaturities[i]));
    }

    // index names (ir, fx) that are later used to build correlation matrix

    std::set<std::string> correlationIndices;

    // loop over currencies and set up ir model data

    std::vector<ext::shared_ptr<IrModelData>> irData;
    std::vector<std::string> currencies;

    for (Size i = 0; i < keys.size(); ++i) {

        std::string key = keys[i];
        QuantLib::ext::shared_ptr<IborIndex> index;
        std::string ccy = tryParseIborIndex(key, index) ? index->currency().code() : key;
        currencies.push_back(ccy);

        if (tryParseIborIndex(key, index))
            correlationIndices.insert(key);
        else
            correlationIndices.insert(swapIndexDiscountCurve(key, std::string(), std::string()));

        Real lambda = parseReal(builder->modelParameter("Reversion", {key, ccy}));
        vector<Real> sigma = parseListOfValues<Real>(builder->modelParameter("Volatility", {key, ccy}), &parseReal);
        vector<Real> sigmaTimes =
            parseListOfValues<Real>(builder->modelParameter("VolatilityTimes", {key, ccy}, false), &parseReal);
        QL_REQUIRE(sigma.size() == sigmaTimes.size() + 1, "there must be n+1 volatilities ("
                                                              << sigma.size() << ") for n volatility times ("
                                                              << sigmaTimes.size() << ")");

        auto data = QuantLib::ext::make_shared<IrLgmData>();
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
        data->floatSpreadMapping() = floatSpreadMapping;

        std::vector<Real> effStrikes;

        if (!isAmerican) {
            effStrikes = strikes[i];
        } else {
            effStrikes.resize(effExpiries.size(), Null<Real>());
            if (strikes[i].size() == 2) {
                if (strikes[i][0] != Null<Real>() && strikes[i][1] != Null<Real>()) {
                    Real t0 = Actual365Fixed().yearFraction(today, expiries[0]);
                    Real t1 = Actual365Fixed().yearFraction(today, expiries[1]);
                    for (Size k = 0; k < effExpiries.size(); ++k) {
                        Real t = Actual365Fixed().yearFraction(today, effExpiries[k]);
                        effStrikes[k] = strikes[i][0] + (strikes[i][1] - strikes[i][0]) / (t1 - t0) * (t - t0);
                    }
                }
            } else {
                effStrikes[0] = strikes[i][0];
            }
        }

        if (calibrationStrategy == CalibrationStrategy::CoterminalATM ||
            calibrationStrategy == CalibrationStrategy::CoterminalDealStrike ||
            calibrationStrategy == CalibrationStrategy::DeltaGammaAdjusted) {

            data->optionExpiries() = expiryDates;
            data->optionTerms() = termDates;
            data->optionStrikes().resize(expiryDates.size(), "ATM");
            if (calibrationStrategy == CalibrationStrategy::CoterminalDealStrike ||
                calibrationStrategy == CalibrationStrategy::DeltaGammaAdjusted) {
                for (Size i = 0; i < effExpiries.size(); ++i) {
                    if (effStrikes[i] != Null<Real>())
                        data->optionStrikes()[i] = std::to_string(effStrikes[i]);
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

        irData.push_back(data);

    } // loop over currencies

    // set up fx model data

    std::vector<QuantLib::ext::shared_ptr<FxData>> fxData;

    for (Size i = 1; i < currencies.size(); ++i) {
        string ccyPair = currencies[i] + currencies.front();
        auto bsData = QuantLib::ext::make_shared<FxBsData>();
        vector<Real> vols =
            parseListOfValues<Real>(builder->modelParameter("FxVolatility", {ccyPair}, true), &parseReal);
        vector<Real> volTimes =
            parseListOfValues<Real>(builder->modelParameter("FxVolatilityTimes", {ccyPair}, false), &parseReal);
        QL_REQUIRE(vols.size() == volTimes.size() + 1, "there must be n+1 FX volatilities ("
                                                           << vols.size() << ") for n volatility times ("
                                                           << volTimes.size() << "), for pair " << ccyPair);

        std::vector<Real> effStrikes;
        if (!isAmerican) {
            effStrikes = fxStrikes[i - 1];
        } else {
            effStrikes.resize(effExpiries.size(), Null<Real>());
            if (fxStrikes[i - 1][0] != Null<Real>() && fxStrikes[i - 1][1] != Null<Real>()) {
                Real t0 = Actual365Fixed().yearFraction(today, expiries[0]);
                Real t1 = Actual365Fixed().yearFraction(today, expiries[1]);
                for (Size k = 0; k < effExpiries.size(); ++k) {
                    Real t = Actual365Fixed().yearFraction(today, effExpiries[k]);
                    effStrikes[k] =
                        fxStrikes[i - 1][0] + (fxStrikes[i - 1][1] - fxStrikes[i - 1][0]) / (t1 - t0) * (t - t0);
                }
            }
        }

        bsData->setDomesticCcy(currencies.front());
        bsData->setForeignCcy(currencies[i]);
        bsData->setCalibrationType(fxCalibration);
        bsData->setCalibrateSigma(fxCalibration == CalibrationType::Bootstrap);
        bsData->setSigmaParamType(ParamType::Piecewise);
        bsData->setSigmaTimes(volTimes);
        bsData->setSigmaValues(vols);
        bsData->setOptionExpiries(expiryDates);
        std::vector<std::string> strikes(expiryDates.size(), "ATMF");
        for (Size i = 0; i < effExpiries.size(); ++i) {
            if (effStrikes[i] != Null<Real>())
                strikes[i] = std::to_string(effStrikes[i]);
        }
        bsData->setOptionStrikes(strikes);

        fxData.push_back(bsData);

        correlationIndices.insert("FX-GENERIC-" + currencies[i] + "-" + currencies[0]);

    } // loop over currency pairs

    // correlations

    std::map<std::pair<std::string, std::string>, Handle<QuantExt::CorrelationTermStructure>> indexCorrelations;
    for (Size i = 0; i < correlationIndices.size(); ++i) {
        for (Size j = 0; j < i; ++j) {
            std::string p1 = *std::next(correlationIndices.begin(), i);
            std::string p2 = *std::next(correlationIndices.begin(), j);
            indexCorrelations[std::make_pair(p1, p2)] =
                builder->market()->correlationCurve(p1, p2, builder->configuration(MarketContext::pricing));
        }
    }

    auto camCorr = getCamCorrelationsFromIndexCorrelations(indexCorrelations);

    // set some flags

    auto rt = builder->globalParameters().find("RunType");
    bool allowChangingFallbacks = rt != builder->globalParameters().end() && rt->second != "SensitivityDelta" &&
                                  rt->second != "SensitivityDeltaGamma";

    auto dc = builder->globalParameters().find("Calibrate");
    bool dontCalibrate = dc != builder->globalParameters().end() && !parseBool(dc->second);

    // build model

    if (irData.size() == 1) {

        auto calib = ext::make_shared<LgmBuilder>(
            builder->market(), ext::dynamic_pointer_cast<IrLgmData>(irData.front()),
            builder->configuration(MarketContext::irCalibration), tolerance, continueOnCalibrationError,
            referenceCalibrationGrid, builder->generateAdditionalResults(), id,
            BlackCalibrationHelper::RelativePriceError, allowChangingFallbacks, allowModelFallbacks, dontCalibrate,
            maxAtmStdDev);

        builder->engineFactory()->modelBuilders().insert(std::make_pair(id, calib));
        return calib->modelAsLgm();

    } else {

        std::string configurationInCcy = builder->configuration(MarketContext::irCalibration);
        std::string configurationXois = builder->configuration(MarketContext::pricing);

        auto calib = ext::make_shared<CrossAssetModelBuilder>(
            builder->market(),
            ext::make_shared<CrossAssetModelData>(irData, fxData, camCorr, tolerance, "LGM", discretization,
                                                  QuantLib::SalvagingAlgorithm::Spectral),
            configurationInCcy, configurationXois, configurationXois, configurationInCcy, configurationInCcy,
            configurationXois, dontCalibrate, continueOnCalibrationError, referenceCalibrationGrid, id,
            allowChangingFallbacks, allowModelFallbacks, maxAtmStdDev);

        builder->engineFactory()->modelBuilders().insert(std::make_pair(id, calib));
        return calib->model();
    }

} // model()

} // namespace data
} // namespace ore
