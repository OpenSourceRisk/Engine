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

#include <ored/model/commodityschwartz2fandersenmodelbuilder.hpp>
#include <ored/model/commodityschwartzmodelbuilder.hpp>
#include <ored/model/crcirbuilder.hpp>
#include <ored/model/crlgmbuilder.hpp>
#include <ored/model/crossassetmodelbuilder.hpp>
#include <ored/model/eqbsbuilder.hpp>
#include <ored/model/fxbsbuilder.hpp>
#include <ored/model/fxhestondata.hpp>
#include <ored/model/fxlvdata.hpp>
#include <ored/model/hestonmodelbuilder.hpp>
#include <ored/model/hwbuilder.hpp>
#include <ored/model/inflation/infdkbuilder.hpp>
#include <ored/model/inflation/infjybuilder.hpp>
#include <ored/model/inflation/infjydata.hpp>
#include <ored/model/irhwmodeldata.hpp>
#include <ored/model/lgmbuilder.hpp>
#include <ored/model/localvolmodelbuilder.hpp>
#include <ored/model/qgbuilder.hpp>
#include <ored/model/structuredmodelerror.hpp>
#include <ored/model/structuredmodelwarning.hpp>
#include <ored/model/utilities.hpp>
#include <ored/utilities/correlationmatrix.hpp>
#include <ored/utilities/dategrid.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/parsers.hpp>

#include <qle/cashflows/jyyoyinflationcouponpricer.hpp>
#include <qle/models/commodityschwartzconstantparametrization.hpp>
#include <qle/models/cpicapfloorhelper.hpp>
#include <qle/models/fxbsconstantparametrization.hpp>
#include <qle/models/fxbspiecewiseconstantparametrization.hpp>
#include <qle/models/fxeqoptionhelper.hpp>
#include <qle/models/fxlvparametrization.hpp>
#include <qle/models/irlgm1fconstantparametrization.hpp>
#include <qle/models/irlgm1fpiecewiseconstanthullwhiteadaptor.hpp>
#include <qle/models/irlgm1fpiecewiseconstantparametrization.hpp>
#include <qle/models/irlgm1fpiecewiselinearparametrization.hpp>
#include <qle/models/projectedcrossassetmodel.hpp>
#include <qle/models/yoycapfloorhelper.hpp>
#include <qle/models/yoyswaphelper.hpp>
#include <qle/pricingengines/analyticcclgmfxoptionengine.hpp>
#include <qle/pricingengines/analyticdkcpicapfloorengine.hpp>
#include <qle/pricingengines/analyticjycpicapfloorengine.hpp>
#include <qle/pricingengines/analyticjyyoycapfloorengine.hpp>
#include <qle/pricingengines/analyticlgmcdsoptionengine.hpp>
#include <qle/pricingengines/analyticlgmswaptionengine.hpp>
#include <qle/pricingengines/analyticxassetlgmeqoptionengine.hpp>
#include <qle/pricingengines/commodityschwartzfutureoptionengine.hpp>
#include <qle/pricingengines/commodityschwartznffutureoptionengine.hpp>
#include <qle/pricingengines/genericmcirfxoptionengine.hpp>
#include <qle/termstructures/simplemclocalvolstochasticratescorrection.hpp>

#include <ql/math/optimization/levenbergmarquardt.hpp>
#include <ql/models/shortrate/calibrationhelpers/swaptionhelper.hpp>
#include <ql/pricingengines/swap/discountingswapengine.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/termstructures/volatility/equityfx/localvoltermstructure.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/utilities/dataformatters.hpp>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/lexical_cast.hpp>

using QuantExt::AnalyticJyCpiCapFloorEngine;
using QuantExt::AnalyticJyYoYCapFloorEngine;
using QuantExt::CpiCapFloorHelper;
using QuantExt::InfDkParametrization;
using QuantExt::IrLgm1fParametrization;
using QuantExt::JyYoYInflationCouponPricer;
using QuantExt::YoYCapFloorHelper;
using QuantExt::YoYSwapHelper;
using QuantLib::DiscountingSwapEngine;
using std::vector;

namespace ore {
namespace data {

CrossAssetModelBuilder::CrossAssetModelBuilder(
    const QuantLib::ext::shared_ptr<Market>& market, const QuantLib::ext::shared_ptr<CrossAssetModelData>& config,
    const std::string& configurationLgmCalibration, const std::string& configurationFxCalibration,
    const std::string& configurationEqCalibration, const std::string& configurationInfCalibration,
    const std::string& configurationCrCalibration, const std::string& configurationFinalModel, const bool dontCalibrate,
    const bool continueOnError, const std::string& referenceCalibrationGrid, const std::string& id,
    const bool allowChangingFallbacksUnderScenarios, const bool allowModelFallbacks)
    : market_(market), config_(config), configurationLgmCalibration_(configurationLgmCalibration),
      configurationFxCalibration_(configurationFxCalibration), configurationEqCalibration_(configurationEqCalibration),
      configurationInfCalibration_(configurationInfCalibration),
      configurationCrCalibration_(configurationCrCalibration),
      configurationComCalibration_(Market::defaultConfiguration), configurationFinalModel_(configurationFinalModel),
      dontCalibrate_(dontCalibrate), continueOnError_(continueOnError),
      referenceCalibrationGrid_(referenceCalibrationGrid), id_(id),
      allowChangingFallbacksUnderScenarios_(allowChangingFallbacksUnderScenarios),
      allowModelFallbacks_(allowModelFallbacks),
      optimizationMethod_(QuantLib::ext::shared_ptr<OptimizationMethod>(new LevenbergMarquardt(1E-8, 1E-8, 1E-8))),
      endCriteria_(EndCriteria(1000, 500, 1E-8, 1E-8, 1E-8)) {

    buildModel();

    // register with sub builders
    for (auto okv : subBuilders_) {
        for (auto ikv : okv.second) {
            registerWith(ikv.second);
        }
    }

    // register market observer with correlations
    marketObserver_ = QuantLib::ext::make_shared<MarketObserver>();
    for (auto const& c : config->correlations())
        marketObserver_->addObservable(c.second);

    // reset market observer's updated flag
    marketObserver_->hasUpdated(true);

    // register with market observer
    registerWith(marketObserver_);
}

Handle<QuantExt::CrossAssetModel> CrossAssetModelBuilder::model() const {
    calculate();
    return model_;
}

const std::vector<Real>& CrossAssetModelBuilder::swaptionCalibrationErrors() {
    calculate();
    return swaptionCalibrationErrors_;
}
const std::vector<Real>& CrossAssetModelBuilder::fxOptionCalibrationErrors() {
    calculate();
    return fxOptionCalibrationErrors_;
}
const std::vector<Real>& CrossAssetModelBuilder::eqOptionCalibrationErrors() {
    calculate();
    return eqOptionCalibrationErrors_;
}
const std::vector<Real>& CrossAssetModelBuilder::inflationCalibrationErrors() {
    calculate();
    return inflationCalibrationErrors_;
}
const std::vector<Real>& CrossAssetModelBuilder::comOptionCalibrationErrors() {
    calculate();
    return comOptionCalibrationErrors_;
}
const std::vector<Real>& CrossAssetModelBuilder::crLgmCalibrationErrors() {
    calculate();
    return crLgmCalibrationErrors_;
}

void CrossAssetModelBuilder::recalibrate() const {
    suspendCalibration_ = false;
    calculate();
}

void CrossAssetModelBuilder::newCalcWithoutRecalibration() const {
    suspendCalibration_ = true;
    calculate();
}

bool CrossAssetModelBuilder::requiresRecalibration() const {
    for (auto okv : subBuilders_)
        for (auto ikv : okv.second)
            if (ikv.second->requiresRecalibration()) {
                DLOG("CrossAssetModelBuilder::requiresRecalbration(): builder for asset type "
                     << okv.first << ", #" << ikv.first << " requires recalibration.");
                return true;
            }
    bool u = marketObserver_->hasUpdated(false);
    if (u) {
        DLOG("CrossAssetModelBuilder::requiresRecalbration(): marketObserver requires recalibration");
        return true;
    }
    DLOG("CrossAssetModelBuilder::requiresRecalbration(): no recalibration required.");
    return false;
}

void CrossAssetModelBuilder::performCalculations() const {
    // if any of the sub models requires a recalibration, we rebuilt the model
    // TODO we could do this more selectively
    if (!dontCalibrate_ && requiresRecalibration() && !suspendCalibration_) {
        // reset market observer update flags
        marketObserver_->hasUpdated(true);
        buildModel();
    }
}

void CrossAssetModelBuilder::resetModelParams(const CrossAssetModel::AssetType t, const Size param, const Size index,
                                              const Size i) const {
    auto mp = model_->MoveParameter(t, param, index, i);
    for (Size idx = 0; idx < mp.size(); ++idx) {
        if (!mp[idx]) {
            model_->setParam(idx, params_[referenceDate_][idx]);
        }
    }
}

void CrossAssetModelBuilder::copyModelParams(const CrossAssetModel::AssetType t0, const Size param0, const Size index0,
                                             const Size i0, const CrossAssetModel::AssetType t1, const Size param1,
                                             const Size index1, const Size i1, const Real mult) const {
    auto mp0 = model_->MoveParameter(t0, param0, index0, i0);
    auto mp1 = model_->MoveParameter(t1, param1, index1, i1);
    auto s0 = 0, s1 = 0;
    for (Size i = 0; i < mp0.size(); ++i)
        if (!mp0[i])
            s0++;
    for (Size i = 0; i < mp1.size(); ++i)
        if (!mp1[i])
            s1++;
    QL_REQUIRE(s0 == s1, "CrossAssetModelBuilder::copyModelParams(): source range size ("
                             << s0 << ") does not match target range size (" << s1 << ") when copying (" << t0 << ","
                             << param0 << "," << index0 << "," << i0 << ") -> (" << t1 << "," << param1 << "," << index1
                             << "," << i1 << ")");
    std::vector<Real> sourceValues(s0);
    for (Size idx0 = 0, count = 0; idx0 < mp0.size(); ++idx0) {
        if (!mp0[idx0]) {
            sourceValues[count++] = params_[referenceDate_][idx0];
        }
    }
    for (Size idx1 = 0, count = 0; idx1 < mp1.size(); ++idx1) {
        if (!mp1[idx1]) {
            model_->setParam(idx1, sourceValues[count++] * mult);
        }
    }
}

void CrossAssetModelBuilder::relinkIrDiscountCurves(
    const std::vector<QuantLib::ext::shared_ptr<QuantExt::Parametrization>>& irParametrizations,
    const std::string& context, const std::string& configuration,
    std::vector<RelinkableHandle<YieldTermStructure>>& irDiscountCurves) const {
    for (Size i = 0; i < irParametrizations.size(); i++) {
        auto p = irParametrizations[i];
        Handle<YieldTermStructure> yts;
        try {
            yts = market_->discountCurve(p->currency().code(), configuration);
        } catch (const std::exception& e) {
            StructuredModelErrorMessage("Error while relinking '" + p->currency().code() +
                                            "' discount curve, context '" + context +
                                            "'. Using a fallback, results depending on this object will be invalid.",
                                        e.what(), id_);
            yts = Handle<YieldTermStructure>(
                QuantLib::ext::make_shared<FlatForward>(0, NullCalendar(), 0.01, Actual365Fixed()));
        }
        irDiscountCurves[i].linkTo(*yts);
        DLOG("Relinked discounting curve for " << p->currency().code() << " for " << context);
    }
}

void CrossAssetModelBuilder::buildModel() const {

    DLOG("Start building CrossAssetModel");

    QL_REQUIRE(market_ != nullptr, "CrossAssetModelBuilder: no market given");

    DLOG("configurations: LgmCalibration "
         << configurationLgmCalibration_ << ", FxCalibration " << configurationFxCalibration_ << ", EqCalibration "
         << configurationEqCalibration_ << ", InfCalibration " << configurationInfCalibration_ << ", CrCalibration"
         << configurationCrCalibration_ << ", ComCalibration" << configurationComCalibration_ << ", FinalModel "
         << configurationFinalModel_);

    if (dontCalibrate_) {
        DLOG("Calibration of the model is disabled.");
    }

    bool buildersAreInitialized = !subBuilders_.empty();

    if (!buildersAreInitialized) {
        QL_REQUIRE(config_->irConfigs().size() > 0, "missing IR configurations");
        QL_REQUIRE(config_->irConfigs().size() == config_->fxConfigs().size() + 1,
                   "FX configuration size " << config_->fxConfigs().size()
                                            << " inconsistent with IR configuration size "
                                            << config_->irConfigs().size());

        swaptionBaskets_.resize(config_->irConfigs().size());
        optionExpiries_.resize(config_->irConfigs().size());
        swaptionMaturities_.resize(config_->irConfigs().size());
        swaptionCalibrationErrors_.resize(config_->irConfigs().size());
        fxOptionBaskets_.resize(config_->fxConfigs().size());
        fxOptionExpiries_.resize(config_->fxConfigs().size());
        fxOptionCalibrationErrors_.resize(config_->fxConfigs().size(), Null<Real>());
        eqOptionBaskets_.resize(config_->eqConfigs().size());
        eqOptionExpiries_.resize(config_->eqConfigs().size());
        eqOptionCalibrationErrors_.resize(config_->eqConfigs().size());
        inflationCalibrationErrors_.resize(config_->infConfigs().size());
        comOptionBaskets_.resize(config_->comConfigs().size());
        comOptionExpiries_.resize(config_->comConfigs().size());
        comOptionCalibrationErrors_.resize(config_->comConfigs().size());
        crLgmOptionBaskets_.resize(config_->crLgmConfigs().size());
        crLgmCalibrationErrors_.resize(config_->crLgmConfigs().size(), Null<Real>());
    }

    // Store information on the number of factors for each process. This is used when requesting a correlation matrix
    // from the CorrelationMatrixBuilder below.
    CorrelationMatrixBuilder::ProcessInfo processInfo;

    // Set the measure
    IrModel::Measure measure = IrModel::Measure::LGM;
    if (config_->measure() == "BA") {
        measure = IrModel::Measure::BA;
        DLOG("Setting measure to BA");
    } else if (config_->measure() == "LGM") {
        measure = IrModel::Measure::LGM;
        DLOG("Setting measure to LGM");
    } else if (config_->measure() == "") {
        DLOG("Defaulting to LGM measure");
    } else {
        QL_FAIL("Measure " << config_->measure() << " not recognized");
    }

    /*******************************************************
     * Build the IR parametrizations and calibration baskets
     */
    std::vector<QuantLib::ext::shared_ptr<QuantExt::Parametrization>> irParametrizations;
    std::vector<RelinkableHandle<YieldTermStructure>> irDiscountCurves;
    std::vector<std::string> currencies, regions, crNames, eqNames, infIndices, comNames;
    std::vector<QuantLib::ext::shared_ptr<LgmBuilder>> lgmBuilder;
    std::vector<QuantLib::ext::shared_ptr<HwBuilder>> hwBuilder;
    std::vector<QuantLib::ext::shared_ptr<QGBuilder>> qgBuilder;
    std::vector<QuantLib::ext::shared_ptr<ModelBuilder>> fxBuilder;
    std::vector<QuantLib::RelinkableHandle<QuantLib::LocalVolTermStructure>> fxLocalVolHandle;
    std::vector<QuantExt::RelinkableHandle<QuantExt::GenericHestonModel>> fxGenericHestonModel;
    std::vector<QuantLib::ext::shared_ptr<EqBsBuilder>> eqBuilder;
    std::vector<QuantLib::ext::shared_ptr<CommoditySchwartzModelBuilder>> csBuilder;
    std::vector<QuantLib::ext::shared_ptr<CommoditySchwartz2fAndersenModelBuilder>> com2fAndersenBuilder;
    std::vector<QuantLib::ext::shared_ptr<CrLgmBuilder>> crLgmBuilder;

    std::set<std::string> recalibratedCurrencies;
    for (Size i = 0; i < config_->irConfigs().size(); i++) {
        auto irConfig = config_->irConfigs()[i];
        DLOG("IR Parametrization " << i << " qualifier " << irConfig->qualifier());
        if (auto ir = QuantLib::ext::dynamic_pointer_cast<IrLgmData>(irConfig)) {
            DLOG("Got LGM Model.");
            if (!buildersAreInitialized) {
                subBuilders_[CrossAssetModel::AssetType::IR][i] = QuantLib::ext::make_shared<LgmBuilder>(
                    market_, ir, configurationLgmCalibration_, config_->bootstrapTolerance(), continueOnError_,
                    referenceCalibrationGrid_, false, id_, BlackCalibrationHelper::RelativePriceError,
                    allowChangingFallbacksUnderScenarios_, allowModelFallbacks_, dontCalibrate_);
            }
            auto builder =
                QuantLib::ext::dynamic_pointer_cast<LgmBuilder>(subBuilders_[CrossAssetModel::AssetType::IR][i]);
            lgmBuilder.push_back(builder);
            if (builder->requiresRecalibration())
                recalibratedCurrencies.insert(builder->parametrization()->currency().code());
            auto parametrization = builder->parametrization();
            swaptionBaskets_[i] = builder->swaptionBasket();
            QL_REQUIRE(std::find(currencies.begin(), currencies.end(), parametrization->currency().code()) ==
                           currencies.end(),
                       "Duplicate IR parameterization for currency "
                           << parametrization->currency().code()
                           << " - are there maybe two indices with the same currency in CrossAssetModelData?");
            currencies.push_back(parametrization->currency().code());
            irParametrizations.push_back(parametrization);
            irDiscountCurves.push_back(builder->discountCurve());
            processInfo[CrossAssetModel::AssetType::IR].emplace_back(ir->ccy(), 1);
        } else if (auto ir = QuantLib::ext::dynamic_pointer_cast<QGModelData>(irConfig)) {
            DLOG("Got QG Model.");
            if (!buildersAreInitialized) {
                subBuilders_[CrossAssetModel::AssetType::IR][i] = QuantLib::ext::make_shared<QGBuilder>(
                    market_, ir, measure, QGModel::Discretization::Euler, true, configurationLgmCalibration_,
                    config_->bootstrapTolerance(), continueOnError_, referenceCalibrationGrid_, false, id_,
                    BlackCalibrationHelper::RelativePriceError, allowChangingFallbacksUnderScenarios_,
                    allowModelFallbacks_, dontCalibrate_);
            }
            auto builder =
                QuantLib::ext::dynamic_pointer_cast<QGBuilder>(subBuilders_[CrossAssetModel::AssetType::IR][i]);
            qgBuilder.push_back(builder);
            if (builder->requiresRecalibration())
                recalibratedCurrencies.insert(builder->parametrization()->currency().code());
            auto parametrization = QuantLib::ext::dynamic_pointer_cast<IrQGParametrization>(builder->parametrization());
            swaptionBaskets_[i] = builder->swaptionBasket();
            QL_REQUIRE(std::find(currencies.begin(), currencies.end(), parametrization->currency().code()) ==
                           currencies.end(),
                       "Duplicate IR parameterization for currency "
                           << parametrization->currency().code()
                           << " - are there maybe two indices with the same currency in CrossAssetModelData?");
            currencies.push_back(parametrization->currency().code());
            irParametrizations.push_back(parametrization);
            irDiscountCurves.push_back(builder->discountCurve());
            processInfo[CrossAssetModel::AssetType::IR].emplace_back(ir->ccy(), parametrization->m() + 1);
        } else if (auto ir = QuantLib::ext::dynamic_pointer_cast<HwModelData>(irConfig)) {
            DLOG("Got HW Model.");
            if (!buildersAreInitialized) {
                subBuilders_[CrossAssetModel::AssetType::IR][i] = QuantLib::ext::make_shared<HwBuilder>(
                    market_, ir, measure, HwModel::Discretization::Euler, true, configurationLgmCalibration_,
                    config_->bootstrapTolerance(), continueOnError_, referenceCalibrationGrid_, false, id_,
                    BlackCalibrationHelper::RelativePriceError, allowChangingFallbacksUnderScenarios_,
                    allowModelFallbacks_, dontCalibrate_);
            }
            auto builder =
                QuantLib::ext::dynamic_pointer_cast<HwBuilder>(subBuilders_[CrossAssetModel::AssetType::IR][i]);
            hwBuilder.push_back(builder);
            if (builder->requiresRecalibration())
                recalibratedCurrencies.insert(builder->parametrization()->currency().code());
            auto parametrization = QuantLib::ext::dynamic_pointer_cast<IrHwParametrization>(builder->parametrization());
            swaptionBaskets_[i] = builder->swaptionBasket();
            QL_REQUIRE(std::find(currencies.begin(), currencies.end(), parametrization->currency().code()) ==
                           currencies.end(),
                       "Duplicate IR parameterization for currency "
                           << parametrization->currency().code()
                           << " - are there maybe two indices with the same currency in CrossAssetModelData?");
            currencies.push_back(parametrization->currency().code());
            irParametrizations.push_back(parametrization);
            irDiscountCurves.push_back(builder->discountCurve());
            processInfo[CrossAssetModel::AssetType::IR].emplace_back(ir->ccy(), parametrization->m());
        }
    }

    QL_REQUIRE(irParametrizations.size() > 0, "missing IR parametrizations");

    QuantLib::Currency domesticCcy = irParametrizations[0]->currency();

    /*******************************************************
     * Build the FX parametrizations and calibration baskets
     */
    std::vector<QuantLib::ext::shared_ptr<QuantExt::Parametrization>> fxParametrizations;
    for (Size i = 0; i < config_->fxConfigs().size(); i++) {
        DLOG("FX Parametrization " << i);

        QuantLib::Currency ccy = ore::data::parseCurrency(config_->fxConfigs()[i]->foreignCcy());
        QuantLib::Currency domCcy = ore::data::parseCurrency(config_->fxConfigs()[i]->domesticCcy());
        std::string pair = ccy.code() + domCcy.code();

        QL_REQUIRE(ccy.code() == irParametrizations[i + 1]->currency().code(),
                   "FX parametrization currency[" << i << "]=" << ccy << " does not match IR currency[" << i + 1
                                                  << "]=" << irParametrizations[i + 1]->currency().code());

        QL_REQUIRE(domCcy == domesticCcy, "FX parametrization [" << i << "]=" << ccy << "/" << domCcy
                                                                 << " does not match domestic ccy " << domesticCcy);

        if (auto fx = QuantLib::ext::dynamic_pointer_cast<FxBsData>(config_->fxConfigs()[i])) {
            if (!buildersAreInitialized) {
                subBuilders_[CrossAssetModel::AssetType::FX][i] = QuantLib::ext::make_shared<FxBsBuilder>(
                    market_, fx, configurationFxCalibration_, referenceCalibrationGrid_, id_);
            }
            auto builder =
                QuantLib::ext::dynamic_pointer_cast<FxBsBuilder>(subBuilders_[CrossAssetModel::AssetType::FX][i]);
            fxBuilder.push_back(builder);
            fxLocalVolHandle.push_back({});
            fxGenericHestonModel.push_back({});
            fxOptionBaskets_[i] = builder->optionBasket();
            fxParametrizations.push_back(builder->parametrization());
            processInfo[CrossAssetModel::AssetType::FX].emplace_back(pair, 1);
        } else if (auto fx = QuantLib::ext::dynamic_pointer_cast<FxLvData>(config_->fxConfigs()[i])) {
            if (!buildersAreInitialized) {
                auto fxVol = market_->fxVol(pair, configurationFxCalibration_);
                DateGrid calibrationGrid(fx->calibrationGrid(),
                                         fxVol->calendar().empty() ? NullCalendar() : fxVol->calendar());
                auto tmp = calibrationGrid.dates();
                std::set<QuantLib::Date> calibrationDates(tmp.begin(), tmp.end());
                subBuilders_[CrossAssetModel::AssetType::FX][i] = QuantLib::ext::make_shared<LocalVolModelBuilder>(
                    market_->discountCurve(domCcy.code(), configurationFxCalibration_),
                    QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
                        market_->fxSpot(pair, configurationFxCalibration_),
                        market_->discountCurve(ccy.code(), configurationFxCalibration_),
                        market_->discountCurve(domCcy.code(), configurationFxCalibration_), fxVol),
                    calibrationDates, std::set<QuantLib::Date>{}, 0, parseLocalVolType(fx->model()),
                    parseListOfValues<Real>(fx->calibrationMoneyness(), parseReal), std::string(), dontCalibrate_,
                    Handle<YieldTermStructure>(), true);
            }
            auto builder = QuantLib::ext::dynamic_pointer_cast<LocalVolModelBuilder>(
                subBuilders_[CrossAssetModel::AssetType::FX][i]);
            fxBuilder.push_back(builder);
            fxLocalVolHandle.push_back(RelinkableHandle<QuantLib::LocalVolTermStructure>());
            fxGenericHestonModel.push_back({});
            fxOptionBaskets_[i].clear();
            fxParametrizations.push_back(QuantLib::ext::make_shared<FxLvParametrization>(
                ccy, market_->fxSpot(pair, configurationFxCalibration_), fxLocalVolHandle.back()));
            processInfo[CrossAssetModel::AssetType::FX].emplace_back(pair, 1);
        } else if (auto fx = QuantLib::ext::dynamic_pointer_cast<FxHestonData>(config_->fxConfigs()[i])) {

            if (!buildersAreInitialized) {
                auto fxVol = market_->fxVol(pair, configurationFxCalibration_);
                DateGrid calibrationGrid(fx->calibrationGrid(),
                                         fxVol->calendar().empty() ? NullCalendar() : fxVol->calendar());
                auto tmp = calibrationGrid.dates();
                std::set<QuantLib::Date> calibrationDates(tmp.begin(), tmp.end());
                subBuilders_[CrossAssetModel::AssetType::FX][i] = QuantLib::ext::make_shared<HestonModelBuilder>(
                    "FX-GENERIC-" + ccy.code() + "-" + domCcy.code(),
                    market_->discountCurve(domCcy.code(), configurationFxCalibration_),
                    QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
                        market_->fxSpot(pair, configurationFxCalibration_),
                        market_->discountCurve(ccy.code(), configurationFxCalibration_),
                        market_->discountCurve(domCcy.code(), configurationFxCalibration_), fxVol),
                    calibrationDates, std::set<QuantLib::Date>{}, 0, std::vector<Period>{},
                    parseListOfValues<Real>(fx->calibrationMoneyness(), parseReal), std::vector<Period>{},
                    parseListOfValues<Real>(fx->initialValues(), parseReal),
                    parseListOfValues<bool>(fx->fixedValues(), parseBool), fx->calibrationMethod(),
                    std::vector<Real>{0.1, 20, 3, 0.9, 0.1}, 0.25, 50, 0.05, 0.05, HestonProcess::QuadraticExponential,
                    std::string(), dontCalibrate_, Handle<YieldTermStructure>{});
            }
            auto builder = QuantLib::ext::dynamic_pointer_cast<HestonModelBuilder>(
                subBuilders_[CrossAssetModel::AssetType::FX][i]);
            fxBuilder.push_back(builder);
            fxLocalVolHandle.push_back(RelinkableHandle<QuantLib::LocalVolTermStructure>());
            fxGenericHestonModel.push_back({});
            fxOptionBaskets_[i].clear();
            fxParametrizations.push_back(QuantLib::ext::make_shared<FxHestonParametrization>(
                ccy, market_->fxSpot(pair, configurationFxCalibration_), fxGenericHestonModel.back()));
            processInfo[CrossAssetModel::AssetType::FX].emplace_back(pair, 2);
        }
    }

    /*******************************************************
     * Build the EQ parametrizations and calibration baskets
     */
    std::vector<QuantLib::ext::shared_ptr<QuantExt::EqBsParametrization>> eqParametrizations;
    for (Size i = 0; i < config_->eqConfigs().size(); i++) {
        DLOG("EQ Parametrization " << i);
        QuantLib::ext::shared_ptr<EqBsData> eq = config_->eqConfigs()[i];
        string eqName = eq->eqName();
        QuantLib::Currency eqCcy = ore::data::parseCurrency(eq->currency());
        QL_REQUIRE(std::find(currencies.begin(), currencies.end(), eqCcy.code()) != currencies.end(),
                   "Currency (" << eqCcy << ") for equity " << eqName << " not covered by CrossAssetModelData");
        if (!buildersAreInitialized) {
            subBuilders_[CrossAssetModel::AssetType::EQ][i] = QuantLib::ext::make_shared<EqBsBuilder>(
                market_, eq, domesticCcy, configurationEqCalibration_, referenceCalibrationGrid_, id_);
        }
        QuantLib::ext::shared_ptr<EqBsBuilder> builder =
            QuantLib::ext::dynamic_pointer_cast<EqBsBuilder>(subBuilders_[CrossAssetModel::AssetType::EQ][i]);
        eqBuilder.push_back(builder);
        QuantLib::ext::shared_ptr<QuantExt::EqBsParametrization> parametrization = builder->parametrization();
        eqOptionBaskets_[i] = builder->optionBasket();
        eqParametrizations.push_back(parametrization);
        eqNames.push_back(eqName);
        processInfo[CrossAssetModel::AssetType::EQ].emplace_back(eqName, 1);
    }

    /*******************************************************
     * Build the INF parametrizations and calibration baskets
     */
    vector<QuantLib::ext::shared_ptr<Parametrization>> infParameterizations;
    for (Size i = 0; i < config_->infConfigs().size(); i++) {
        QuantLib::ext::shared_ptr<InflationModelData> imData = config_->infConfigs()[i];
        DLOG("Inflation parameterisation (" << i << ") for index " << imData->index());
        if (auto dkData = QuantLib::ext::dynamic_pointer_cast<InfDkData>(imData)) {
            if (!buildersAreInitialized) {
                subBuilders_[CrossAssetModel::AssetType::INF][i] = QuantLib::ext::make_shared<InfDkBuilder>(
                    market_, dkData, configurationInfCalibration_, referenceCalibrationGrid_, dontCalibrate_);
            }
            QuantLib::ext::shared_ptr<InfDkBuilder> builder =
                QuantLib::ext::dynamic_pointer_cast<InfDkBuilder>(subBuilders_[CrossAssetModel::AssetType::INF][i]);
            infParameterizations.push_back(builder->parametrization());
            processInfo[CrossAssetModel::AssetType::INF].emplace_back(dkData->index(), 1);
        } else if (auto jyData = QuantLib::ext::dynamic_pointer_cast<InfJyData>(imData)) {
            if (!buildersAreInitialized) {
                // for linked real rate params we have to resize the real rate params here again, because their time
                // grid might have been overwritten in the ir calibration step
                if (jyData->linkRealRateParamsToNominalRateParams()) {
                    Size ccyIndex = std::distance(currencies.begin(),
                                                  std::find(currencies.begin(), currencies.end(), jyData->currency()));
                    VolatilityParameter rrVol = jyData->realRateVolatility();
                    ReversionParameter rrRev = jyData->realRateReversion();
                    rrVol.setCalibrate(false);
                    rrRev.setCalibrate(false);
                    auto volTimes = irParametrizations[ccyIndex]->parameterTimes(0);
                    auto volValues = irParametrizations[ccyIndex]->parameterValues(0);
                    auto revTimes = irParametrizations[ccyIndex]->parameterTimes(1);
                    auto revValues = irParametrizations[ccyIndex]->parameterValues(1);
                    rrVol.setTimes(std::vector<Real>(volTimes.begin(), volTimes.end()));
                    rrRev.setTimes(std::vector<Real>(revTimes.begin(), revTimes.end()));
                    rrVol.setValues(std::vector<Real>(volValues.begin(), volValues.end()));
                    rrRev.setValues(std::vector<Real>(revValues.begin(), revValues.end()));
                    rrVol.mult(jyData->linkedRealRateVolatilityScaling());
                    jyData->setRealRateReversion(rrRev);
                    jyData->setRealRateVolatility(rrVol);
                }
                subBuilders_[CrossAssetModel::AssetType::INF][i] = QuantLib::ext::make_shared<InfJyBuilder>(
                    market_, jyData, configurationInfCalibration_, referenceCalibrationGrid_, dontCalibrate_);
            }
            auto builder =
                QuantLib::ext::dynamic_pointer_cast<InfJyBuilder>(subBuilders_[CrossAssetModel::AssetType::INF][i]);
            infParameterizations.push_back(builder->parameterization());
            processInfo[CrossAssetModel::AssetType::INF].emplace_back(jyData->index(), 2);
        } else {
            QL_FAIL("CrossAssetModelBuilder expects either DK or JY inflation model data.");
        }
        infIndices.push_back(imData->index());
    }

    /*******************************************************
     * Build the CR parametrizations and calibration baskets
     */
    // LGM (if any)
    std::vector<QuantLib::ext::shared_ptr<QuantExt::CrLgm1fParametrization>> crLgmParametrizations;
    for (Size i = 0; i < config_->crLgmConfigs().size(); ++i) {
        LOG("CR LGM Parametrization " << i);
        QuantLib::ext::shared_ptr<CrLgmData> cr = config_->crLgmConfigs()[i];
        string crName = cr->qualifier();
        if (!buildersAreInitialized) {
            subBuilders_[CrossAssetModel::AssetType::CR][i] = QuantLib::ext::make_shared<CrLgmBuilder>(
                market_, cr, configurationCrCalibration_, referenceCalibrationGrid_, id_);
        }
        auto builder =
            QuantLib::ext::dynamic_pointer_cast<CrLgmBuilder>(subBuilders_[CrossAssetModel::AssetType::CR][i]);
        crLgmBuilder.push_back(builder);
        QuantLib::ext::shared_ptr<QuantExt::CrLgm1fParametrization> parametrization = builder->parametrization();
        crLgmOptionBaskets_[i] = builder->optionBasket();
        crLgmParametrizations.push_back(parametrization);
        crNames.push_back(crName);
        processInfo[CrossAssetModel::AssetType::CR].emplace_back(crName, 1);
    }

    // CIR (if any)
    std::vector<QuantLib::ext::shared_ptr<QuantExt::CrCirppParametrization>> crCirParametrizations;
    for (Size i = 0; i < config_->crCirConfigs().size(); ++i) {
        LOG("CR CIR Parametrization " << i);
        QuantLib::ext::shared_ptr<CrCirData> cr = config_->crCirConfigs()[i];
        string crName = cr->qualifier();
        if (!buildersAreInitialized) {
            subBuilders_[CrossAssetModel::AssetType::CR][i] =
                QuantLib::ext::make_shared<CrCirBuilder>(market_, cr, configurationCrCalibration_);
        }
        auto builder =
            QuantLib::ext::dynamic_pointer_cast<CrCirBuilder>(subBuilders_[CrossAssetModel::AssetType::CR][i]);
        QuantLib::ext::shared_ptr<QuantExt::CrCirppParametrization> parametrization = builder->parametrization();
        crCirParametrizations.push_back(parametrization);
        crNames.push_back(crName);
        processInfo[CrossAssetModel::AssetType::CR].emplace_back(crName, 1);
    }

    /*******************************************************
     * Build the COM parametrizations and calibration baskets
     */
    std::vector<QuantLib::ext::shared_ptr<QuantExt::CommoditySchwartzParametrization>> comParametrizations;
    std::vector<QuantLib::ext::shared_ptr<QuantExt::CommoditySchwartz2fAndersenParametrization>>
        com2fAndersenParametrizations;

    for (Size i = 0; i < config_->comConfigs().size(); i++) {
        DLOG("COM Parametrization " << i);
        QuantLib::ext::shared_ptr<CommoditySchwartzData> comConfig = config_->comConfigs()[i];

        if (auto com = QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz1fData>(comConfig)){
            string comName = com->name();
            DLOG("COM 1f Parametrization for name " << comName);
            QuantLib::Currency comCcy = ore::data::parseCurrency(com->currency());
            QL_REQUIRE(std::find(currencies.begin(), currencies.end(), comCcy.code()) != currencies.end(),
                    "Currency (" << comCcy << ") for commodity " << comName << " not covered by CrossAssetModelData");
            if (!buildersAreInitialized) {
                subBuilders_[CrossAssetModel::AssetType::COM][i] =
                    QuantLib::ext::make_shared<CommoditySchwartzModelBuilder>(
                        market_, com, domesticCcy, configurationComCalibration_, referenceCalibrationGrid_);
            }
            auto builder = QuantLib::ext::dynamic_pointer_cast<CommoditySchwartzModelBuilder>(
                subBuilders_[CrossAssetModel::AssetType::COM][i]);
            if (dontCalibrate_)
                builder->freeze();
            csBuilder.push_back(builder);
            QuantLib::ext::shared_ptr<QuantExt::CommoditySchwartzParametrization> parametrization =
                builder->parametrization();
            comOptionBaskets_[i] = builder->optionBasket();
            comParametrizations.push_back(parametrization);
            comNames.push_back(comName);
            processInfo[CrossAssetModel::AssetType::COM].emplace_back(comName, 1);
        } else if (auto com = QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenData>(comConfig)) {
            string comName = com->name();
            DLOG("COM 2f Andersen Parametrization for name " << comName);
            QuantLib::Currency comCcy = ore::data::parseCurrency(com->currency());
            QL_REQUIRE(std::find(currencies.begin(), currencies.end(), comCcy.code()) != currencies.end(),
                    "Currency (" << comCcy << ") for commodity " << comName << " not covered by CrossAssetModelData");
            if (!buildersAreInitialized) {
                subBuilders_[CrossAssetModel::AssetType::COM][i] =
                    QuantLib::ext::make_shared<CommoditySchwartz2fAndersenModelBuilder>(
                        market_, com, domesticCcy, configurationComCalibration_, referenceCalibrationGrid_);
            }
            auto builder = QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenModelBuilder>(
                subBuilders_[CrossAssetModel::AssetType::COM][i]);
            if (dontCalibrate_)
                builder->freeze();
            com2fAndersenBuilder.push_back(builder);
            QuantLib::ext::shared_ptr<QuantExt::CommoditySchwartz2fAndersenParametrization> parametrization =
                builder->parametrization();
            comOptionBaskets_[i] = builder->optionBasket();
            com2fAndersenParametrizations.push_back(parametrization);
            comNames.push_back(comName);
            processInfo[CrossAssetModel::AssetType::COM].emplace_back(comName, parametrization->m());
        }
    }


    /*******************************************************
     * Build the CrState parametrizations
     */
    std::vector<QuantLib::ext::shared_ptr<QuantExt::CrStateParametrization>> crStateParametrizations;
    for (Size i = 0; i < config_->numberOfCreditStates(); i++) {
        DLOG("CrState Parametrization " << i);
        crStateParametrizations.push_back(QuantLib::ext::make_shared<QuantExt::CrStateParametrization>(i));
        processInfo[CrossAssetModel::AssetType::CrState].emplace_back(std::to_string(i), 1);
    }

    std::vector<QuantLib::ext::shared_ptr<QuantExt::Parametrization>> parametrizations;
    for (Size i = 0; i < irParametrizations.size(); i++)
        parametrizations.push_back(irParametrizations[i]);
    for (Size i = 0; i < fxParametrizations.size(); i++)
        parametrizations.push_back(fxParametrizations[i]);
    parametrizations.insert(parametrizations.end(), infParameterizations.begin(), infParameterizations.end());
    for (Size i = 0; i < crLgmParametrizations.size(); i++)
        parametrizations.push_back(crLgmParametrizations[i]);
    for (Size i = 0; i < crCirParametrizations.size(); i++)
        parametrizations.push_back(crCirParametrizations[i]);
    for (Size i = 0; i < eqParametrizations.size(); i++)
        parametrizations.push_back(eqParametrizations[i]);
    for (Size i = 0; i < comParametrizations.size(); i++)
        parametrizations.push_back(comParametrizations[i]);
    for (Size i = 0; i < com2fAndersenParametrizations.size(); i++)
        parametrizations.push_back(com2fAndersenParametrizations[i]);
    for (Size i = 0; i < crStateParametrizations.size(); i++)
        parametrizations.push_back(crStateParametrizations[i]);

    QL_REQUIRE(fxParametrizations.size() == irParametrizations.size() - 1,
               "mismatch in IR (" << irParametrizations.size() << ") / FX (" << fxParametrizations.size()
                                  << ") parametrization sizes");

    /******************************
     * Build the correlation matrix
     */
    DLOG("CrossAssetModelBuilder: adding correlations.");
    CorrelationMatrixBuilder cmb;

    for (auto it = config_->correlations().begin(); it != config_->correlations().end(); it++) {
        cmb.addCorrelation(it->first.first, it->first.second, it->second);
    }

    Matrix corrMatrix = cmb.correlationMatrix(processInfo);

    DLOG("CAM correlation matrix:");
    DLOGGERSTREAM(corrMatrix);

    /*****************************
     * Build the cross asset model
     */

    model_.linkTo(QuantLib::ext::make_shared<QuantExt::CrossAssetModel>(
        parametrizations, corrMatrix, config_->getSalvagingAlgorithm(), measure, config_->discretization(),
        parseIntegrationPolicy(config_->integrationPolicy()), config_->piecewiseIntegration()));

    /* Store initial params to ensure identical start values when recalibrating a component.
       This is only used for fx, eq, inf, cr, com, for ir this is handled in LgmBuilder directly.
       Therefore it does not matter that the IR parameters are calibrated at this point already. */

    Date today = Settings::instance().evaluationDate();
    if (referenceDate_ != today) {
        referenceDate_ = today;
        params_[referenceDate_] = model_->params();
    }

    /*************************
     * Calibrate IR components
     */

    for (Size i = 0; i < lgmBuilder.size(); i++) {
        DLOG("IR Calibration LGM " << i);
        swaptionCalibrationErrors_[i] = lgmBuilder[i]->error();
    }

    for (Size i = 0; i < hwBuilder.size(); i++) {
        DLOG("IR Calibration HW " << i);
        swaptionCalibrationErrors_[i] = hwBuilder[i]->error();
    }

    for (Size i = 0; i < qgBuilder.size(); i++) {
        DLOG("IR Calibration QG " << i);
        swaptionCalibrationErrors_[i] = qgBuilder[i]->error();
    }

    /*************************
     * Relink IR discount curves to curves used for FX calibration
     */
    relinkIrDiscountCurves(irParametrizations, "FX calibration", configurationFxCalibration_, irDiscountCurves);

    /*************************
     * Calibrate FX components
     */

    for (Size i = 0; i < fxParametrizations.size(); i++) {

        DLOG("FX Calibration " << i);

        auto bsBuilder = QuantLib::ext::dynamic_pointer_cast<ore::data::FxBsBuilder>(fxBuilder[i]);
        auto lvBuilder = QuantLib::ext::dynamic_pointer_cast<ore::data::LocalVolModelBuilder>(fxBuilder[i]);
        auto hestonBuilder = QuantLib::ext::dynamic_pointer_cast<ore::data::HestonModelBuilder>(fxBuilder[i]);

        if (!fxBuilder[i]->requiresRecalibration() &&
            recalibratedCurrencies.find(fxParametrizations[i]->currency().code()) == recalibratedCurrencies.end() &&
            recalibratedCurrencies.find(domesticCcy.code()) == recalibratedCurrencies.end() &&
            (!lvBuilder || !fxLocalVolHandle[i].empty()) && (!hestonBuilder || !fxGenericHestonModel[i].empty())) {
            DLOG("FX Calibration "
                 << i << " skipped, since neither fx builder nor ir models in dom / for ccy were recalibrated.");
            continue;
        }

        if (bsBuilder) {

            auto fx = QuantLib::ext::dynamic_pointer_cast<FxBsData>(config_->fxConfigs()[i]);

            if (fx->calibrationType() == CalibrationType::None || !fx->calibrateSigma()) {
                DLOG("FX Calibration " << i << " skipped");
                continue;
            }

            bool piecewiseCalibration =
                fx->calibrationType() == CalibrationType::Bootstrap && fx->sigmaParamType() == ParamType::Piecewise;

            // if we calibrate against two LGM1F components, we can use the analytical engine, otherwise we have
            // to use the generic mc engine

            if (model_->modelType(CrossAssetModel::AssetType::IR, 0) == CrossAssetModel::ModelType::LGM1F &&
                model_->modelType(CrossAssetModel::AssetType::IR, i + 1) == CrossAssetModel::ModelType::LGM1F) {

                // Analytic Engine path

                auto engine = ext::make_shared<QuantExt::AnalyticCcLgmFxOptionEngine>(model_, i);
                engine->cache(true);
                std::for_each(fxOptionBaskets_[i].begin(), fxOptionBaskets_[i].end(),
                              [&engine](auto& p) { p->setPricingEngine(engine); });
            } else {

                // Generic MC Engine path

                auto corr = getProjectedCrossAssetModelCorrelations(*model_, {{CrossAssetModel::AssetType::IR, 0},
                                                                              {CrossAssetModel::AssetType::IR, i + 1},
                                                                              {CrossAssetModel::AssetType::FX, i}});

                if (!piecewiseCalibration) {

                    std::set<Date> allExpiries;
                    std::for_each(fxOptionBaskets_[i].begin(), fxOptionBaskets_[i].end(), [&allExpiries](auto& p) {
                        allExpiries.insert(
                            ext::static_pointer_cast<FxEqOptionHelper>(p)->option()->exercise()->lastDate());
                    });
                    auto engine = ext::make_shared<GenericMcIrFxOptionEngine>(
                        model_->irModel(0), model_->irModel(i + 1), model_->fxModel(i), corr, 1 << 13, 24, allExpiries);
                    for (Size k = 0; k < fxOptionBaskets_[i].size(); ++k) {
                        fxOptionBaskets_[i][k]->setPricingEngine(engine);
                    }

                } else {

                    for (Size k = 0; k < fxOptionBaskets_[i].size(); ++k) {
                        auto engine = ext::make_shared<GenericMcIrFxOptionEngine>(
                            model_->irModel(0), model_->irModel(i + 1), model_->fxModel(i), corr, 1 << 13, 24,
                            std::set<Date>{ext::static_pointer_cast<FxEqOptionHelper>(fxOptionBaskets_[i][k])
                                               ->option()
                                               ->exercise()
                                               ->lastDate()},
                            k == 0 ? 0.0 : model_->fxModel(i)->parametrizationBase()->parameterTimes(0)[k - 1]);
                        fxOptionBaskets_[i][k]->setPricingEngine(engine);
                    }
                }
            }

            if (!dontCalibrate_) {
                // reset to initial params to ensure identical calibration outcomes for identical baskets
                resetModelParams(CrossAssetModel::AssetType::FX, 0, i, Null<Size>());

                if (piecewiseCalibration)
                    model_->calibrateBsVolatilitiesIterative(CrossAssetModel::AssetType::FX, i, fxOptionBaskets_[i],
                                                             *optimizationMethod_, endCriteria_);
                else
                    model_->calibrateBsVolatilitiesGlobal(CrossAssetModel::AssetType::FX, i, fxOptionBaskets_[i],
                                                          *optimizationMethod_, endCriteria_);

                DLOG("FX " << fx->foreignCcy() << " calibration errors:");
                fxOptionCalibrationErrors_[i] = getCalibrationError(fxOptionBaskets_[i]);
                auto fxParam = QuantLib::ext::dynamic_pointer_cast<FxBsParametrization>(fxParametrizations[i]);
                if (fx->calibrationType() == CalibrationType::Bootstrap) {
                    if (fabs(fxOptionCalibrationErrors_[i]) < config_->bootstrapTolerance()) {
                        DLOGGERSTREAM("Calibration details:");
                        DLOGGERSTREAM(getCalibrationDetails(fxOptionBaskets_[i], fxParam, irParametrizations[0]));
                        DLOGGERSTREAM("rmse = " << fxOptionCalibrationErrors_[i]);
                    } else {
                        std::string exceptionMessage =
                            "FX BS " + fx->foreignCcy() + " index " + std::to_string(i) + " calibration error " +
                            std::to_string(fxOptionCalibrationErrors_[i]) + " exceeds tolerance " +
                            std::to_string(config_->bootstrapTolerance());
                        StructuredModelWarningMessage("Failed to calibrate FX BS Model", exceptionMessage, id_).log();
                        WLOGGERSTREAM("Calibration details:");
                        WLOGGERSTREAM(getCalibrationDetails(fxOptionBaskets_[i], fxParam, irParametrizations[0]));
                        WLOGGERSTREAM("rmse = " << fxOptionCalibrationErrors_[i]);
                        if (!continueOnError_)
                            QL_FAIL(exceptionMessage);
                    }
                }
            }
            bsBuilder->setCalibrationDone();

        } else if (lvBuilder) {

            auto config = QuantLib::ext::dynamic_pointer_cast<FxLvData>(config_->fxConfigs()[i]);

            if (config->stochasticRatesCorrection() == "None") {

                fxLocalVolHandle[i].linkTo(
                    *lvBuilder->model()->generalizedBlackScholesProcesses().front()->localVolatility());

            } else if (config->stochasticRatesCorrection() == "SimpleMc") {

                Real maxTime = irDiscountCurves[0]->timeFromReference(*lvBuilder->simulationDates().rbegin());

                fxLocalVolHandle[i].linkTo(QuantLib::ext::make_shared<SimpleMcLocalVolStochasticRatesCorrection>(
                    lvBuilder->model()->generalizedBlackScholesProcesses().front()->blackVolatility(),
                    lvBuilder->model()->generalizedBlackScholesProcesses().front()->localVolatility(),
                    model_->irModel(0), model_->irModel(i + 1), model_->fxModel(i), irDiscountCurves[0],
                    irDiscountCurves[i + 1], model_->correlation(), maxTime,
                    config->simpleMcParameters().calibrationMoneynessMin(),
                    config->simpleMcParameters().calibrationMoneynessMax(),
                    config->simpleMcParameters().timeStepsPerYear(), config->simpleMcParameters().nStrikes(),
                    config->simpleMcParameters().samples(), config->simpleMcParameters().d2CdK2Threshold(),
                    config->simpleMcParameters().nPasses()));

            } else {
                QL_FAIL("FxLv model: StochasticRatesCorrection '" << config->stochasticRatesCorrection()
                                                                  << "' not known, expected 'None', 'SimpleMc'");
            }

        } else if (hestonBuilder) {
            auto corr = getProjectedCrossAssetModelCorrelations(*model_, {{CrossAssetModel::AssetType::IR, 0},
                                                                          {CrossAssetModel::AssetType::IR, i + 1},
                                                                          {CrossAssetModel::AssetType::FX, i}});
            hestonBuilder->setStochasticIrParameters(model_->irModel(0), model_->irModel(i + 1), corr);
            fxGenericHestonModel[i].linkTo(hestonBuilder->model()->genericHestonModels().front());
        }
    }

    /*************************
     * Rebuild cross asset model
     */

    /* Make sure, everything is up to date. For example, the arguments of an fx heston components will not be reflected
       in the CrossAssetModel arguments at this point, because the FxHestonParametrization did not provide them
       at construction time. Also, the FxHestonModel needs to be rebuilt to make sure the calibrated arguments are
       set in this model component. */

    model_.linkTo(QuantLib::ext::make_shared<QuantExt::CrossAssetModel>(
        parametrizations, corrMatrix, config_->getSalvagingAlgorithm(), measure, config_->discretization(),
        parseIntegrationPolicy(config_->integrationPolicy()), config_->piecewiseIntegration()));

    /*************************
     * Relink IR discount curves to curves used for EQ calibration
     */
    relinkIrDiscountCurves(irParametrizations, "EQ calibration", configurationEqCalibration_, irDiscountCurves);

    /*************************
     * Calibrate EQ components
     */

    for (Size i = 0; i < eqParametrizations.size(); i++) {
        QuantLib::ext::shared_ptr<EqBsData> eq = config_->eqConfigs()[i];
        if (!eq->calibrateSigma()) {
            DLOG("EQ Calibration " << i << " skipped");
            continue;
        }

        if (!eqBuilder[i]->requiresRecalibration() &&
            recalibratedCurrencies.find(eq->currency()) == recalibratedCurrencies.end()) {
            DLOG("EQ Calibration " << i
                                   << " skipped, since neither eq builder nor ir model in eq ccy were recalibrated.");
            continue;
        }

        DLOG("EQ Calibration " << i);
        // attach pricing engines to helpers
        Currency eqCcy = eqParametrizations[i]->currency();
        Size eqCcyIdx = model_->ccyIndex(eqCcy);
        QuantLib::ext::shared_ptr<QuantExt::AnalyticXAssetLgmEquityOptionEngine> engine =
            QuantLib::ext::make_shared<QuantExt::AnalyticXAssetLgmEquityOptionEngine>(model_, i, eqCcyIdx);
        for (Size j = 0; j < eqOptionBaskets_[i].size(); j++)
            eqOptionBaskets_[i][j]->setPricingEngine(engine);

        if (!dontCalibrate_) {
            // reset to initial params to ensure identical calibration outcomes for identical baskets
            resetModelParams(CrossAssetModel::AssetType::EQ, 0, i, Null<Size>());

            if (eq->calibrationType() == CalibrationType::Bootstrap && eq->sigmaParamType() == ParamType::Piecewise)
                model_->calibrateBsVolatilitiesIterative(CrossAssetModel::AssetType::EQ, i, eqOptionBaskets_[i],
                                                         *optimizationMethod_, endCriteria_);
            else
                model_->calibrateBsVolatilitiesGlobal(CrossAssetModel::AssetType::EQ, i, eqOptionBaskets_[i],
                                                      *optimizationMethod_, endCriteria_);
            DLOG("EQ " << eq->eqName() << " calibration errors:");
            eqOptionCalibrationErrors_[i] = getCalibrationError(eqOptionBaskets_[i]);
            if (eq->calibrationType() == CalibrationType::Bootstrap) {
                if (fabs(eqOptionCalibrationErrors_[i]) < config_->bootstrapTolerance()) {
                    DLOGGERSTREAM("Calibration details:");
                    DLOGGERSTREAM(
                        getCalibrationDetails(eqOptionBaskets_[i], eqParametrizations[i], irParametrizations[0]));
                    DLOGGERSTREAM("rmse = " << eqOptionCalibrationErrors_[i]);
                } else {
                    std::string exceptionMessage =
                        "EQ BS " + eq->eqName() + " index " + std::to_string(i) + " calibration error " +
                        std::to_string(eqOptionCalibrationErrors_[i]) + " exceeds tolerance " +
                        std::to_string(config_->bootstrapTolerance());
                    StructuredModelWarningMessage("Failed to calibrate EQ BS Model", exceptionMessage, id_).log();
                    WLOGGERSTREAM("Calibration details:");
                    WLOGGERSTREAM(
                        getCalibrationDetails(eqOptionBaskets_[i], eqParametrizations[i], irParametrizations[0]));
                    WLOGGERSTREAM("rmse = " << eqOptionCalibrationErrors_[i]);
                    if (!continueOnError_)
                        QL_FAIL(exceptionMessage);
                }
            }
        }
        eqBuilder[i]->setCalibrationDone();
    }

    /*************************
     * Calibrate COM components
     */
    Size csBuilderIndex = 0;
    Size com2fAndersenBuilderIndex = 0;
    for (Size i = 0; i < comParametrizations.size() + com2fAndersenParametrizations.size(); i++) {
        QuantLib::ext::shared_ptr<CommoditySchwartzData> comConfig = config_->comConfigs()[i];
        if (auto comData = QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz1fData>(comConfig)) {
            const Size comIndex = csBuilderIndex++;
            QuantLib::ext::shared_ptr<CommoditySchwartzModel> comModel =
                QuantLib::ext::dynamic_pointer_cast<CommoditySchwartzModel>(model_->comModel(i));

            if (comData->calibrationType() == CalibrationType::None ||
                (comData->calibrateSigma() == false && comData->calibrateKappa() == false &&
                 comData->calibrateSeasonality() == false)) {
                LOG("COM calibration is deactivated in the CommoditySchwartzModelData for name " << comData->name());
                continue;
            }

            DLOG("COM 1-factor Calibration " << i);
            // attach pricing engines to helpers
            QuantLib::ext::shared_ptr<QuantExt::CommoditySchwartzFutureOptionEngine> engine =
                QuantLib::ext::make_shared<QuantExt::CommoditySchwartzFutureOptionEngine>(comModel);
            for (Size j = 0; j < comOptionBaskets_[i].size(); j++)
                comOptionBaskets_[i][j]->setPricingEngine(engine);

            // reset to initial params to ensure identical calibration outcomes for identical baskets
            for (Size p = 0; p < comParametrizations[comIndex]->numberOfParameters(); ++p)
                resetModelParams(CrossAssetModel::AssetType::COM, p, i, Null<Size>());

            if (!dontCalibrate_) {
                if (comData->calibrationType() == CalibrationType::BestFit) {
                    map<Size, bool> toCalibrate;
                    toCalibrate[0] = comData->calibrateSigma();
                    toCalibrate[1] = comData->calibrateKappa();
                    toCalibrate[2] = comData->calibrateSeasonality();
                    // calibrate the model.
                    model_->calibrateComSchwartz1fGlobal(CrossAssetModel::AssetType::COM, i, comOptionBaskets_[i],
                                                         *optimizationMethod_, endCriteria_, toCalibrate);
                } else if (comData->calibrationType() == CalibrationType::Bootstrap) {
                    if (comData->calibrateKappa())
                        WLOG("CommoditySchwartzModel: skip kappa calibration for name " << comData->name()
                                                                                        << " in BOOTSTRAP mode");
                    if (comData->calibrateSigma())
                        WLOG("CommoditySchwartzModel: skip sigma calibration for name " << comData->name()
                                                                                        << " in BOOTSTRAP mode");
                    QL_REQUIRE(comData->seasonalityParamType() == ParamType::Piecewise,
                               "CommoditySchwartzModel: Bootstrap calibration implemented only for time dependent "
                               "seasonaltiy");
                    // reset to initial params to ensure identical calibration outcomes for identical baskets
                    if (comData->periodicExtrapolation()) {
                        // calibrate the periodic seasonality pillars first (parameter block 3)
                        Size n = comData->periodPillars();
                        QL_REQUIRE(comOptionBaskets_[i].size() >= n,
                                   "CommoditySchwartzModel: periodPillars=" << n
                                                                            << " exceeds number of calibration options "
                                                                            << comOptionBaskets_[i].size());
                        std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> pillarHelpers(
                            comOptionBaskets_[i].begin(), comOptionBaskets_[i].begin() + n);
                        model_->calibrateComSchwartz1fPeriodicSeasonalityIterative(
                            CrossAssetModel::AssetType::COM, i, pillarHelpers, *optimizationMethod_, endCriteria_);
                    }
                    model_->calibrateComSchwartz1fSeasonalityIterative(
                        CrossAssetModel::AssetType::COM, i, comOptionBaskets_[i], *optimizationMethod_, endCriteria_);
                } else {
                    // 1. Bestfit
                    WLOG("CommoditySchwartzModel: First, BESTFIT calibration for name " << comData->name());
                    map<Size, bool> toCalibrate;
                    toCalibrate[0] = comData->calibrateSigma();
                    toCalibrate[1] = comData->calibrateKappa();
                    if (toCalibrate[0] || toCalibrate[1]) {
                        // calibrate the model.
                        model_->calibrateComSchwartz1fGlobal(CrossAssetModel::AssetType::COM, i, comOptionBaskets_[i],
                                                             *optimizationMethod_, endCriteria_, toCalibrate);
                    } else {
                        WLOG("CommoditySchwartzModel: skip sigma and kappa calibration for name "
                             << comData->name() << " in BESTFIT mode");
                    }
                    TLOGGERSTREAM("Calibration details:");
                    TLOGGERSTREAM(getCalibrationDetails(comOptionBaskets_[i], comParametrizations[comIndex]));
                    TLOGGERSTREAM("rmse = " << comOptionCalibrationErrors_[i]);
                    WLOG("CommoditySchwartzModel: BESTFIT rmse for name " << comData->name() << " = "
                                                                          << getCalibrationError(comOptionBaskets_[i]));
                    // 2. Bootstrap
                    WLOG("CommoditySchwartzModel: second, BOOTSTRAP calibration for name " << comData->name());
                    if (comData->calibrateSeasonality()) {
                        if (comData->periodicExtrapolation()) {
                            // calibrate the periodic seasonality pillars first (parameter block 3)
                            Size n = comData->periodPillars();
                            QL_REQUIRE(comOptionBaskets_[i].size() >= n,
                                       "CommoditySchwartzModel: periodPillars=" << n
                                                                                << " exceeds number of calibration options "
                                                                                << comOptionBaskets_[i].size());
                            std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> pillarHelpers(
                                comOptionBaskets_[i].begin(), comOptionBaskets_[i].begin() + n);
                            model_->calibrateComSchwartz1fPeriodicSeasonalityIterative(
                                CrossAssetModel::AssetType::COM, i, pillarHelpers, *optimizationMethod_, endCriteria_);
                        }
                        model_->calibrateComSchwartz1fSeasonalityIterative(
                            CrossAssetModel::AssetType::COM, i, comOptionBaskets_[i], *optimizationMethod_, endCriteria_);
                    } else {
                        WLOG("CommoditySchwartzModel: skip seasonality calibration for name " << comData->name()
                                                                                              << " in BESTFIT mode");
                    }
                }

                DLOG("COM " << comData->name() << " calibration errors:");
                comOptionCalibrationErrors_[i] = getCalibrationError(comOptionBaskets_[i]);
                if (fabs(comOptionCalibrationErrors_[i]) < config_->bootstrapTolerance()) {
                    TLOGGERSTREAM("Calibration details:");
                    TLOGGERSTREAM(getCalibrationDetails(comOptionBaskets_[i], comParametrizations[comIndex]));
                    TLOGGERSTREAM("rmse = " << comOptionCalibrationErrors_[i]);
                } else {
                    std::string exceptionMessage =
                        "COM " + comData->name() + " index " + std::to_string(i) + " calibration error " +
                        std::to_string(comOptionCalibrationErrors_[i]) + " exceeds tolerance " +
                        std::to_string(config_->bootstrapTolerance());
                    StructuredModelWarningMessage("Failed to calibrate COM Model", exceptionMessage, id_).log();
                    WLOGGERSTREAM("Calibration details:");
                    WLOGGERSTREAM(getCalibrationDetails(comOptionBaskets_[i], comParametrizations[comIndex]));
                    WLOGGERSTREAM("rmse = " << comOptionCalibrationErrors_[i]);
                    if (!continueOnError_)
                        QL_FAIL(exceptionMessage);
                }
            }
            csBuilder[comIndex]->setCalibrationDone();
        } else if (auto com2fAndersenData =
                       QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenData>(comConfig)) {
            const Size com2fIndex = com2fAndersenBuilderIndex++;
            QuantLib::ext::shared_ptr<CommoditySchwartzNfModel> comNfModel =
                QuantLib::ext::dynamic_pointer_cast<CommoditySchwartzNfModel>(model_->comModel(i));

            QL_REQUIRE(comNfModel, "It is not a CommoditySchwartzNfModel");
            if (com2fAndersenData->calibrationType() == CalibrationType::None ||
                (com2fAndersenData->calibrateSigmaShort() == false &&
                 com2fAndersenData->calibrateSigmaLong() == false && com2fAndersenData->calibrateRho() == false &&
                 com2fAndersenData->calibrateKappa() == false && com2fAndersenData->calibrateSeasonality() == false)) {
                LOG("COM calibration is deactivated in the CommoditySchwartz2fAndersenData for name "
                    << com2fAndersenData->name());
                continue;
            }

            DLOG("COM 2-factor Andersen Calibration " << i);
            // attach pricing engines to helpers
            QuantLib::ext::shared_ptr<QuantExt::CommoditySchwartzNfFutureOptionEngine> engine =
                QuantLib::ext::make_shared<QuantExt::CommoditySchwartzNfFutureOptionEngine>(comNfModel);
            for (Size j = 0; j < comOptionBaskets_[i].size(); j++)
                comOptionBaskets_[i][j]->setPricingEngine(engine);

            // reset to initial params to ensure identical calibration outcomes for identical baskets
            for (Size p = 0; p < com2fAndersenParametrizations[com2fIndex]->numberOfParameters(); ++p)
                resetModelParams(CrossAssetModel::AssetType::COM, p, i, Null<Size>());

            if (!dontCalibrate_) {
                if (com2fAndersenData->calibrationType() == CalibrationType::BestFit) {
                    map<Size, bool> toCalibrate;
                    toCalibrate[0] = com2fAndersenData->calibrateSigmaShort();
                    toCalibrate[1] = com2fAndersenData->calibrateSigmaLong();
                    toCalibrate[2] = com2fAndersenData->calibrateRho();
                    toCalibrate[3] = com2fAndersenData->calibrateKappa();
                    toCalibrate[4] = com2fAndersenData->calibrateSeasonality();
                    toCalibrate[5] = com2fAndersenData->periodicExtrapolation();
                    // calibrate the model.
                    model_->calibrateAndersenGlobal(CrossAssetModel::AssetType::COM, i, comOptionBaskets_[i],
                                                    *optimizationMethod_, endCriteria_, toCalibrate);
                } else if (com2fAndersenData->calibrationType() == CalibrationType::Bootstrap) {
                    if (com2fAndersenData->calibrateSigmaShort())
                        WLOG("CommoditySchwartzNfModel: skip sigma short calibration for name "
                             << com2fAndersenData->name() << " in BOOTSTRAP mode");
                    if (com2fAndersenData->calibrateSigmaLong())
                        WLOG("CommoditySchwartzNfModel: skip sigma long calibration for name "
                             << com2fAndersenData->name() << " in BOOTSTRAP mode");
                    if (com2fAndersenData->calibrateRho())
                        WLOG("CommoditySchwartzNfModel: skip rho calibration for name " << com2fAndersenData->name()
                                                                                        << " in BOOTSTRAP mode");
                    if (com2fAndersenData->calibrateKappa())
                        WLOG("CommoditySchwartzNfModel: skip kappa calibration for name " << com2fAndersenData->name()
                                                                                          << " in BOOTSTRAP mode");
                    QL_REQUIRE(com2fAndersenData->seasonalityParamType() == ParamType::Piecewise,
                               "CommoditySchwartzNfModel: Bootstrap calibration implemented only for time dependent "
                               "seasonaltiy");
                    if (com2fAndersenData->periodicExtrapolation()) {
                        Size periodPillars = com2fAndersenData->periodPillars();
                        QL_REQUIRE(
                            comOptionBaskets_[i].size() >= periodPillars,
                            "CommoditySchwartzNfModel: insufficient calibration helpers for periodic seasonality");
                        std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> periodicSeasonalityHelpers(
                            comOptionBaskets_[i].begin(), comOptionBaskets_[i].begin() + periodPillars);
                        model_->calibrateAndersenPeriodicSeasonalityIterative(CrossAssetModel::AssetType::COM, i,
                                                                              periodicSeasonalityHelpers,
                                                                              *optimizationMethod_, endCriteria_);
                    }
                    // calibrate the model.
                    model_->calibrateAndersenSeasonalityIterative(
                        CrossAssetModel::AssetType::COM, i, comOptionBaskets_[i], *optimizationMethod_, endCriteria_);
                } else {
                    // 1. Bestfit
                    WLOG("CommoditySchwartzNfModel: First, BESTFIT calibration for name " << com2fAndersenData->name());
                    map<Size, bool> toCalibrate;
                    toCalibrate[0] = com2fAndersenData->calibrateSigmaShort();
                    toCalibrate[1] = com2fAndersenData->calibrateSigmaLong();
                    toCalibrate[2] = com2fAndersenData->calibrateRho();
                    toCalibrate[3] = com2fAndersenData->calibrateKappa();
                    
                    if (toCalibrate[0] || toCalibrate[1] || toCalibrate[2] || toCalibrate[3]) {
                        // calibrate the model.
                        model_->calibrateAndersenGlobal(CrossAssetModel::AssetType::COM, i, comOptionBaskets_[i],
                                                        *optimizationMethod_, endCriteria_, toCalibrate);
                    } else {
                        WLOG("CommoditySchwartzNfModel: skip sigma and kappa calibration for name "
                             << com2fAndersenData->name() << " in BESTFIT mode");
                    }
                    WLOG("CommoditySchwartzNfModel: BESTFIT rmse for name " << com2fAndersenData->name() << " = "
                                                                            << getCalibrationError(comOptionBaskets_[i]));
                    TLOGGERSTREAM("Calibration details:");
                    TLOGGERSTREAM(getCalibrationDetails(comOptionBaskets_[i], com2fAndersenParametrizations[com2fIndex]));
                    // 2. Bootstrap
                    WLOG("CommoditySchwartzNfModel: Second, BOOTSTRAP calibration for name "
                         << com2fAndersenData->name());
                    if (com2fAndersenData->calibrateSeasonality()) {
                        if (com2fAndersenData->periodicExtrapolation()) {
                            Size periodPillars = com2fAndersenData->periodPillars();
                            QL_REQUIRE(
                                comOptionBaskets_[i].size() >= periodPillars,
                                "CommoditySchwartzNfModel: insufficient calibration helpers for periodic seasonality");
                            std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> periodicSeasonalityHelpers(
                                comOptionBaskets_[i].begin(), comOptionBaskets_[i].begin() + periodPillars);
                            model_->calibrateAndersenPeriodicSeasonalityIterative(CrossAssetModel::AssetType::COM, i,
                                                                                  periodicSeasonalityHelpers,
                                                                                  *optimizationMethod_, endCriteria_);
                        }
                        model_->calibrateAndersenSeasonalityIterative(
                            CrossAssetModel::AssetType::COM, i, comOptionBaskets_[i], *optimizationMethod_,
                            endCriteria_);
                    } else {
                        WLOG("CommoditySchwartzNfModel: skip seasonality calibration for name "
                             << com2fAndersenData->name() << " in BESTFIT mode");
                    }
                }

                DLOG("COM " << com2fAndersenData->name() << " calibration errors:");
                comOptionCalibrationErrors_[i] = getCalibrationError(comOptionBaskets_[i]);
                if (fabs(comOptionCalibrationErrors_[i]) < config_->bootstrapTolerance()) {
                    TLOGGERSTREAM("Calibration details:");
                    TLOGGERSTREAM(getCalibrationDetails(comOptionBaskets_[i],
                                                        com2fAndersenParametrizations[com2fIndex]));
                    TLOGGERSTREAM("rmse = " << comOptionCalibrationErrors_[i]);
                } else {
                    std::string exceptionMessage =
                        "COM " + com2fAndersenData->name() + " index " + std::to_string(i) + " calibration error " +
                        std::to_string(comOptionCalibrationErrors_[i]) + " exceeds tolerance " +
                        std::to_string(config_->bootstrapTolerance());
                    StructuredModelWarningMessage("Failed to calibrate COM Model", exceptionMessage, id_).log();
                    WLOGGERSTREAM("Calibration details:");
                    WLOGGERSTREAM(getCalibrationDetails(comOptionBaskets_[i],
                                                        com2fAndersenParametrizations[com2fIndex]));
                    WLOGGERSTREAM("rmse = " << comOptionCalibrationErrors_[i]);
                    if (!continueOnError_)
                        QL_FAIL(exceptionMessage);
                }
            }
            com2fAndersenBuilder[com2fIndex]->setCalibrationDone();
        } else {
            LOG("" << i << "th COM parametrization is neither 1f nor 2f-Andersen, skipping calibration.");
        }
    }

    /*************************
     * Relink IR discount curves to curves used for CR calibration
     */
    relinkIrDiscountCurves(irParametrizations, "CR calibration", configurationCrCalibration_, irDiscountCurves);

    /*************************
     * Calibrate CR LGM components
     */
    for (Size i = 0; i < crLgmParametrizations.size(); ++i) {
        QuantLib::ext::shared_ptr<CrLgmData> crData = config_->crLgmConfigs()[i];

        if (crData->calibrationType() == CalibrationType::None || (!crData->calibrateA() && !crData->calibrateH())) {
            LOG("CR LGM calibration is deactivated in the CrLgmData for name " << crData->qualifier());
            continue;
        }

        if (crLgmOptionBaskets_[i].empty()) {
            DLOG("CR LGM Calibration " << i << " skipped, empty calibration basket");
            continue;
        }

        DLOG("CR LGM Calibration " << i);

        std::string crName = crData->qualifier();
        Currency crCcy = crData->ccy().empty() ? domesticCcy : parseCurrency(crData->ccy());
        Size crCcyIdx = model_->ccyIndex(crCcy);
        Real recovery = market_->recoveryRate(crName, configurationCrCalibration_)->value();

        // attach pricing engines to helpers, i is the credit component index (LGM components come first)
        auto engine = QuantLib::ext::make_shared<QuantExt::AnalyticLgmCdsOptionEngine>(model_, i, crCcyIdx, recovery);
        for (Size j = 0; j < crLgmOptionBaskets_[i].size(); ++j)
            crLgmOptionBaskets_[i][j]->setPricingEngine(engine);

        if (!dontCalibrate_) {
            if (crData->calibrateA() && !crData->calibrateH()) {
                resetModelParams(CrossAssetModel::AssetType::CR, 0, i, Null<Size>());
                model_->calibrateCrLgm1fVolatilitiesIterative(i, crLgmOptionBaskets_[i], *optimizationMethod_,
                                                              endCriteria_);
            } else if (!crData->calibrateA() && crData->calibrateH()) {
                resetModelParams(CrossAssetModel::AssetType::CR, 1, i, Null<Size>());
                model_->calibrateCrLgm1fReversionsIterative(i, crLgmOptionBaskets_[i], *optimizationMethod_,
                                                            endCriteria_);
            } else {
                QL_FAIL("CR LGM " << crName
                                  << ": simultaneous calibration of volatility and reversion is not supported");
            }

            DLOG("CR LGM " << crName << " calibration errors:");
            crLgmCalibrationErrors_[i] = getCalibrationError(crLgmOptionBaskets_[i]);
            if (crData->calibrationType() == CalibrationType::Bootstrap) {
                if (fabs(crLgmCalibrationErrors_[i]) < config_->bootstrapTolerance()) {
                    TLOGGERSTREAM("rmse = " << crLgmCalibrationErrors_[i]);
                } else {
                    std::string exceptionMessage = "CR LGM " + crName + " index " + std::to_string(i) +
                                                   " calibration error " + std::to_string(crLgmCalibrationErrors_[i]) +
                                                   " exceeds tolerance " +
                                                   std::to_string(config_->bootstrapTolerance());
                    StructuredModelWarningMessage("Failed to calibrate CR LGM Model", exceptionMessage, id_).log();
                    WLOGGERSTREAM("rmse = " << crLgmCalibrationErrors_[i]);
                    if (!continueOnError_)
                        QL_FAIL(exceptionMessage);
                }
            }
        }
        crLgmBuilder[i]->setCalibrationDone();
    }

    /*************************
     * Relink IR discount curves to curves used for CR calibration
     */
    relinkIrDiscountCurves(irParametrizations, "CR calibration", configurationCrCalibration_, irDiscountCurves);

    /*************************
     * Calibrate CR LGM components
     */
    for (Size i = 0; i < crLgmParametrizations.size(); ++i) {
        QuantLib::ext::shared_ptr<CrLgmData> crData = config_->crLgmConfigs()[i];

        if (crData->calibrationType() == CalibrationType::None || (!crData->calibrateA() && !crData->calibrateH())) {
            LOG("CR LGM calibration is deactivated in the CrLgmData for name " << crData->qualifier());
            continue;
        }

        if (crLgmOptionBaskets_[i].empty()) {
            DLOG("CR LGM Calibration " << i << " skipped, empty calibration basket");
            continue;
        }

        DLOG("CR LGM Calibration " << i);

        std::string crName = crData->qualifier();
        Currency crCcy = crData->ccy().empty() ? domesticCcy : parseCurrency(crData->ccy());
        Size crCcyIdx = model_->ccyIndex(crCcy);
        Real recovery = market_->recoveryRate(crName, configurationCrCalibration_)->value();

        // attach pricing engines to helpers, i is the credit component index (LGM components come first)
        auto engine = QuantLib::ext::make_shared<QuantExt::AnalyticLgmCdsOptionEngine>(model_, i, crCcyIdx, recovery);
        for (Size j = 0; j < crLgmOptionBaskets_[i].size(); ++j)
            crLgmOptionBaskets_[i][j]->setPricingEngine(engine);

        if (!dontCalibrate_) {
            if (crData->calibrateA() && !crData->calibrateH()) {
                resetModelParams(CrossAssetModel::AssetType::CR, 0, i, Null<Size>());
                model_->calibrateCrLgm1fVolatilitiesIterative(i, crLgmOptionBaskets_[i], *optimizationMethod_,
                                                              endCriteria_);
            } else if (!crData->calibrateA() && crData->calibrateH()) {
                resetModelParams(CrossAssetModel::AssetType::CR, 1, i, Null<Size>());
                model_->calibrateCrLgm1fReversionsIterative(i, crLgmOptionBaskets_[i], *optimizationMethod_,
                                                            endCriteria_);
            } else {
                QL_FAIL("CR LGM " << crName
                                  << ": simultaneous calibration of volatility and reversion is not supported");
            }

            DLOG("CR LGM " << crName << " calibration errors:");
            crLgmCalibrationErrors_[i] = getCalibrationError(crLgmOptionBaskets_[i]);
            if (crData->calibrationType() == CalibrationType::Bootstrap) {
                if (fabs(crLgmCalibrationErrors_[i]) < config_->bootstrapTolerance()) {
                    TLOGGERSTREAM("rmse = " << crLgmCalibrationErrors_[i]);
                } else {
                    std::string exceptionMessage = "CR LGM " + crName + " index " + std::to_string(i) +
                                                   " calibration error " + std::to_string(crLgmCalibrationErrors_[i]) +
                                                   " exceeds tolerance " +
                                                   std::to_string(config_->bootstrapTolerance());
                    StructuredModelWarningMessage("Failed to calibrate CR LGM Model", exceptionMessage, id_).log();
                    WLOGGERSTREAM("rmse = " << crLgmCalibrationErrors_[i]);
                    if (!continueOnError_)
                        QL_FAIL(exceptionMessage);
                }
            }
        }
        crLgmBuilder[i]->setCalibrationDone();
    }

    /*************************
     * Relink IR discount curves to curves used for INF calibration
     */
    relinkIrDiscountCurves(irParametrizations, "INF calibration", configurationInfCalibration_, irDiscountCurves);

    // Calibrate INF components
    for (Size i = 0; i < infParameterizations.size(); i++) {
        QuantLib::ext::shared_ptr<InflationModelData> imData = config_->infConfigs()[i];
        if (auto dkData = QuantLib::ext::dynamic_pointer_cast<InfDkData>(imData)) {
            auto dkParam = QuantLib::ext::dynamic_pointer_cast<InfDkParametrization>(infParameterizations[i]);
            QL_REQUIRE(dkParam, "Expected DK model data to have given a DK parameterisation.");
            const auto& builder = subBuilders_.at(CrossAssetModel::AssetType::INF).at(i);
            const auto& dkBuilder = QuantLib::ext::dynamic_pointer_cast<InfDkBuilder>(builder);
            if (!dkBuilder->requiresRecalibration() &&
                recalibratedCurrencies.find(infParameterizations[i]->currency().code()) ==
                    recalibratedCurrencies.end()) {
                DLOG("Skipping inf dk calibration "
                     << i << " since neither inf builder nor ir model in inf ccy were recalibrated.");
                continue;
            }
            calibrateInflation(*dkData, i, dkBuilder->optionBasket(), dkParam);
            dkBuilder->setCalibrationDone();
        } else if (auto jyData = QuantLib::ext::dynamic_pointer_cast<InfJyData>(imData)) {
            auto jyParam = QuantLib::ext::dynamic_pointer_cast<InfJyParameterization>(infParameterizations[i]);
            QL_REQUIRE(jyParam, "Expected JY model data to have given a JY parameterisation.");
            const auto& builder = subBuilders_.at(CrossAssetModel::AssetType::INF).at(i);
            const auto& jyBuilder = QuantLib::ext::dynamic_pointer_cast<InfJyBuilder>(builder);
            if (!jyBuilder->requiresRecalibration() &&
                recalibratedCurrencies.find(infParameterizations[i]->currency().code()) ==
                    recalibratedCurrencies.end()) {
                DLOG("Skipping inf jy calibration "
                     << i << " since neither inf builder nor ir model in inf ccy were recalibrated.");
                continue;
            }
            calibrateInflation(*jyData, i, jyBuilder, jyParam);
            jyBuilder->setCalibrationDone();
        } else {
            QL_FAIL("CrossAssetModelBuilder expects either DK or JY inflation model data.");
        }
    }

    /*************************
     * Relink IR discount curves to final model curves
     */
    relinkIrDiscountCurves(irParametrizations, "final model curves assignment", configurationFinalModel_,
                           irDiscountCurves);

    DLOG("Building CrossAssetModel done");
}

void CrossAssetModelBuilder::forceRecalculate() {
    forceCalibration_ = true;
    ModelBuilder::forceRecalculate();
    forceCalibration_ = false;
}

void CrossAssetModelBuilder::calibrateInflation(
    const InfDkData& data, Size modelIdx, const vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& cb,
    const QuantLib::ext::shared_ptr<InfDkParametrization>& inflationParam) const {

    LOG("Calibrate DK inflation model for inflation index " << data.index());

    if ((!data.volatility().calibrate() && !data.reversion().calibrate()) ||
        (data.calibrationType() == CalibrationType::None)) {
        LOG("Calibration of DK inflation model for inflation index " << data.index() << " not requested.");
        return;
    }

    Handle<ZeroInflationIndex> zInfIndex =
        market_->zeroInflationIndex(model_->infdk(modelIdx)->name(), configurationInfCalibration_);
    Real baseCPI = dontCalibrate_ ? 100. : zInfIndex->fixing(zInfIndex->zeroInflationTermStructure()->baseDate());
    auto engine = QuantLib::ext::make_shared<QuantExt::AnalyticDkCpiCapFloorEngine>(model_, modelIdx, baseCPI);
    for (Size j = 0; j < cb.size(); j++)
        cb[j]->setPricingEngine(engine);

    if (dontCalibrate_)
        return;

    if (data.volatility().calibrate() && !data.reversion().calibrate()) {
        // reset to initial params to ensure identical calibration outcomes for identical baskets
        resetModelParams(CrossAssetModel::AssetType::INF, 0, modelIdx, Null<Size>());
        if (data.calibrationType() == CalibrationType::Bootstrap && data.volatility().type() == ParamType::Piecewise) {
            model_->calibrateInfDkVolatilitiesIterative(modelIdx, cb, *optimizationMethod_, endCriteria_);
        } else {
            model_->calibrateInfDkVolatilitiesGlobal(modelIdx, cb, *optimizationMethod_, endCriteria_);
        }
    } else if (!data.volatility().calibrate() && data.reversion().calibrate()) {
        // reset to initial params to ensure identical calibration outcomes for identical baskets
        resetModelParams(CrossAssetModel::AssetType::INF, 1, modelIdx, Null<Size>());
        if (data.calibrationType() == CalibrationType::Bootstrap && data.reversion().type() == ParamType::Piecewise) {
            model_->calibrateInfDkReversionsIterative(modelIdx, cb, *optimizationMethod_, endCriteria_);
        } else {
            model_->calibrateInfDkReversionsGlobal(modelIdx, cb, *optimizationMethod_, endCriteria_);
        }
    } else {
        model_->calibrate(cb, *optimizationMethod_, endCriteria_);
    }

    DLOG("INF (DK) " << data.index() << " calibration errors:");
    inflationCalibrationErrors_[modelIdx] = getCalibrationError(cb);
    if (data.calibrationType() == CalibrationType::Bootstrap) {
        if (fabs(inflationCalibrationErrors_[modelIdx]) < config_->bootstrapTolerance()) {
            DLOGGERSTREAM("Calibration details:");
            DLOGGERSTREAM(getCalibrationDetails(cb, inflationParam, false));
            DLOGGERSTREAM("rmse = " << inflationCalibrationErrors_[modelIdx]);
        } else {
            string exceptionMessage = "INF (DK) " + data.index() + " index " + std::to_string(modelIdx) +
                                      " calibration error " + std::to_string(inflationCalibrationErrors_[modelIdx]) +
                                      " exceeds tolerance " + std::to_string(config_->bootstrapTolerance());
            StructuredModelWarningMessage("Failed to calibrate INF DK Model", exceptionMessage, id_).log();
            WLOGGERSTREAM("Calibration details:");
            WLOGGERSTREAM(getCalibrationDetails(cb, inflationParam, false));
            WLOGGERSTREAM("rmse = " << inflationCalibrationErrors_[modelIdx]);
            if (!continueOnError_)
                QL_FAIL(exceptionMessage);
        }
    }
}

void CrossAssetModelBuilder::calibrateInflation(
    const InfJyData& data, Size modelIdx, const QuantLib::ext::shared_ptr<InfJyBuilder>& jyBuilder,
    const QuantLib::ext::shared_ptr<InfJyParameterization>& inflationParam) const {

    LOG("Calibrate JY inflation model for inflation index " << data.index());

    const auto& rrVol = data.realRateVolatility();
    const auto& rrRev = data.realRateReversion();
    const auto& idxVol = data.indexVolatility();

    // Check if calibration is needed at all.
    if ((!rrVol.calibrate() && !rrRev.calibrate() && !idxVol.calibrate()) ||
        (data.calibrationType() == CalibrationType::None)) {
        LOG("Calibration of JY inflation model for inflation index " << data.index() << " not requested.");
        LOG("Real    rate vol times   : " << inflationParam->parameterTimes(0));
        LOG("Real    rate vol values  : " << inflationParam->parameterValues(0));
        LOG("Real    rate rev times   : " << inflationParam->parameterTimes(1));
        LOG("Real    rate rev values  : " << inflationParam->parameterValues(1));
        LOG("R/N conversion   times   : " << inflationParam->parameterTimes(2));
        LOG("R/N conversion   values  : " << inflationParam->parameterValues(2));
        return;
    }

    Handle<ZeroInflationIndex> zInfIndex =
        market_->zeroInflationIndex(model_->infjy(modelIdx)->name(), configurationInfCalibration_);

    // We will need the 2 baskets of helpers
    auto rrBasket = jyBuilder->realRateBasket();
    auto idxBasket = jyBuilder->indexBasket();

    // Attach engines to the helpers.
    setJyPricingEngine(modelIdx, rrBasket, false);
    setJyPricingEngine(modelIdx, idxBasket, false);

    if (dontCalibrate_)
        return;

    // Single basket of helpers is useful in various places below.
    vector<QuantLib::ext::shared_ptr<CalibrationHelper>> allHelpers = rrBasket;
    allHelpers.insert(allHelpers.end(), idxBasket.begin(), idxBasket.end());

    // Calibration configuration.
    const auto& cc = data.calibrationConfiguration();

    // if we link the real rate params to the nominal rate params, we copy them over now (ir calibration is done at this
    // point)
    if (data.linkRealRateParamsToNominalRateParams()) {
        Size irIdx = model_->ccyIndex(model_->infjy(modelIdx)->currency());
        // the multiplier is applied to the raw model value which is squared to get the actual vol value
        copyModelParams(CrossAssetModel::AssetType::IR, 0, irIdx, Null<Size>(), CrossAssetModel::AssetType::INF, 0,
                        modelIdx, Null<Size>(), std::sqrt(data.linkedRealRateVolatilityScaling()));
        copyModelParams(CrossAssetModel::AssetType::IR, 1, irIdx, Null<Size>(), CrossAssetModel::AssetType::INF, 1,
                        modelIdx, Null<Size>(), 1.0);
    }

    if (data.calibrationType() == CalibrationType::BestFit) {

        // If calibration type is BestFit, do a global optimisation on the parameters that need to be calibrated.
        DLOG("Calibration BestFit of JY inflation model for inflation index " << data.index() << " requested.");

        // Indicate the parameters to calibrate
        map<Size, bool> toCalibrate;
        toCalibrate[0] = rrVol.calibrate();
        toCalibrate[1] = rrRev.calibrate();
        toCalibrate[2] = idxVol.calibrate();

        // Calibrate the model.
        resetModelParams(CrossAssetModel::AssetType::INF, 0, modelIdx, Null<Size>());
        resetModelParams(CrossAssetModel::AssetType::INF, 1, modelIdx, Null<Size>());
        resetModelParams(CrossAssetModel::AssetType::INF, 2, modelIdx, Null<Size>());
        model_->calibrateInfJyGlobal(modelIdx, allHelpers, *optimizationMethod_, endCriteria_, toCalibrate);

    } else {

        // Calibration type is now Bootstrap, there are multiple options.
        QL_REQUIRE(data.calibrationType() == CalibrationType::Bootstrap,
                   "JY inflation calibration expected a " << "calibration type of None, BestFit or Bootstrap.");
        QL_REQUIRE(!(rrRev.calibrate() && rrVol.calibrate()),
                   "Calibrating both the "
                       << "real rate reversion and real rate volatility using Bootstrap is not supported.");

        if ((!rrVol.calibrate() && !rrRev.calibrate()) && idxVol.calibrate()) {

            // Bootstrap the inflation index volatility only.
            DLOG("Bootstrap calibration of JY index volatility for index " << data.index() << ".");
            QL_REQUIRE(idxVol.type() == ParamType::Piecewise,
                       "Index volatility parameter should be Piecewise for " << "a Bootstrap calibration.");
            // reset to initial params to ensure identical calibration outcomes for identical baskets
            resetModelParams(CrossAssetModel::AssetType::INF, 2, modelIdx, Null<Size>());
            model_->calibrateInfJyIterative(modelIdx, 2, idxBasket, *optimizationMethod_, endCriteria_);

        } else if (rrVol.calibrate() && !idxVol.calibrate()) {

            // Bootstrap the real rate volatility only
            DLOG("Bootstrap calibration of JY real rate volatility for index " << data.index() << ".");
            QL_REQUIRE(rrVol.type() == ParamType::Piecewise,
                       "Real rate volatility parameter should be " << "Piecewise for a Bootstrap calibration.");
            // reset to initial params to ensure identical calibration outcomes for identical baskets
            resetModelParams(CrossAssetModel::AssetType::INF, 0, modelIdx, Null<Size>());
            model_->calibrateInfJyIterative(modelIdx, 0, rrBasket, *optimizationMethod_, endCriteria_);

        } else if (rrRev.calibrate() && !idxVol.calibrate()) {

            // Bootstrap the real rate reversion only
            DLOG("Bootstrap calibration of JY real rate reversion for index " << data.index() << ".");
            QL_REQUIRE(rrRev.type() == ParamType::Piecewise,
                       "Real rate reversion parameter should be " << "Piecewise for a Bootstrap calibration.");
            // reset to initial params to ensure identical calibration outcomes for identical baskets
            resetModelParams(CrossAssetModel::AssetType::INF, 1, modelIdx, Null<Size>());
            model_->calibrateInfJyIterative(modelIdx, 1, rrBasket, *optimizationMethod_, endCriteria_);

        } else if ((rrVol.calibrate() && idxVol.calibrate()) || (rrRev.calibrate() && idxVol.calibrate())) {

            if (rrVol.calibrate()) {
                DLOG("Bootstrap calibration of JY real rate volatility and index volatility for index " << data.index()
                                                                                                        << ".");
            } else {
                DLOG("Bootstrap calibration of JY real rate reversion and index volatility for index " << data.index()
                                                                                                       << ".");
            }

            // Bootstrap the real rate volatility and the index volatility
            Size rrIdx = rrVol.calibrate() ? 0 : 1;
            Size numIts = 0;
            inflationCalibrationErrors_[modelIdx] = getCalibrationError(allHelpers);

            // reset to initial params to ensure identical calibration outcomes for identical baskets
            resetModelParams(CrossAssetModel::AssetType::INF, 2, modelIdx, Null<Size>());
            resetModelParams(CrossAssetModel::AssetType::INF, rrIdx, modelIdx, Null<Size>());

            while (inflationCalibrationErrors_[modelIdx] >
                       std::min(cc.rmseTolerance(), config_->bootstrapTolerance()) &&
                   numIts < cc.maxIterations()) {
                model_->calibrateInfJyIterative(modelIdx, 2, idxBasket, *optimizationMethod_, endCriteria_);
                model_->calibrateInfJyIterative(modelIdx, rrIdx, rrBasket, *optimizationMethod_, endCriteria_);
                numIts++;
                inflationCalibrationErrors_[modelIdx] = getCalibrationError(allHelpers);
            }

            DLOG("Bootstrap calibration of JY model stopped with number of iterations "
                 << numIts << " and rmse equal to " << std::scientific << std::setprecision(6)
                 << inflationCalibrationErrors_[modelIdx] << ".");

        } else {
            QL_FAIL("JY inflation bootstrap calibration does not support the combination of real rate volatility = "
                    << std::boolalpha << rrVol.calibrate() << ", real rate reversion = " << rrRev.calibrate() << " and "
                    << "index volatility = " << idxVol.calibrate() << ".");
        }
    }

    // Log the calibration details.
    DLOG("INF (JY) " << data.index() << " model parameters after calibration:");
    DLOG("Real    rate vol times   : " << inflationParam->parameterTimes(0));
    DLOG("Real    rate vol values  : " << inflationParam->parameterValues(0));
    DLOG("Real    rate rev times   : " << inflationParam->parameterTimes(1));
    DLOG("Real    rate rev values  : " << inflationParam->parameterValues(1));
    DLOG("R/N conversion   times   : " << inflationParam->parameterTimes(2));
    DLOG("R/N conversion   values  : " << inflationParam->parameterValues(2));
    DLOG("INF (JY) " << data.index() << " calibration errors:");
    inflationCalibrationErrors_[modelIdx] = getCalibrationError(allHelpers);
    if (data.calibrationType() == CalibrationType::Bootstrap) {
        if (fabs(inflationCalibrationErrors_[modelIdx]) < config_->bootstrapTolerance()) {
            DLOGGERSTREAM("Calibration details:");
            DLOGGERSTREAM(getCalibrationDetails(rrBasket, idxBasket, inflationParam, rrVol.calibrate()));
            DLOGGERSTREAM("rmse = " << inflationCalibrationErrors_[modelIdx]);
        } else {
            std::stringstream ss;
            ss << "INF (JY) " << data.index() << " index " << modelIdx << " calibration error " << std::scientific
               << inflationCalibrationErrors_[modelIdx] << " exceeds tolerance " << config_->bootstrapTolerance();
            string exceptionMessage = ss.str();
            StructuredModelWarningMessage("Failed to calibrate INF JY Model", exceptionMessage, id_).log();
            WLOGGERSTREAM("Calibration details:");
            WLOGGERSTREAM(getCalibrationDetails(rrBasket, idxBasket, inflationParam, rrVol.calibrate()));
            WLOGGERSTREAM("rmse = " << inflationCalibrationErrors_[modelIdx]);
            if (!continueOnError_)
                QL_FAIL(exceptionMessage);
        }
    }

    LOG("Finished calibrating JY inflation model for inflation index " << data.index());
}

void CrossAssetModelBuilder::setJyPricingEngine(
    Size modelIdx, const vector<QuantLib::ext::shared_ptr<CalibrationHelper>>& calibrationBasket,
    bool indexIsInterpolated) const {

    DLOG("Start setting pricing engines on JY calibration instruments.");

    // JY supports three types of calibration helpers. Generally, all of the calibration instruments in a basket will
    // be of the same type but we support all three here.
    QuantLib::ext::shared_ptr<PricingEngine> cpiCapFloorEngine;
    QuantLib::ext::shared_ptr<PricingEngine> yoyCapFloorEngine;
    QuantLib::ext::shared_ptr<PricingEngine> yoySwapEngine;
    QuantLib::ext::shared_ptr<InflationCouponPricer> yoyCouponPricer;

    for (auto& ci : calibrationBasket) {

        if (QuantLib::ext::shared_ptr<CpiCapFloorHelper> h =
                QuantLib::ext::dynamic_pointer_cast<CpiCapFloorHelper>(ci)) {
            if (!cpiCapFloorEngine) {
                cpiCapFloorEngine = QuantLib::ext::make_shared<AnalyticJyCpiCapFloorEngine>(*model_, modelIdx);
            }
            h->setPricingEngine(cpiCapFloorEngine);
            continue;
        }

        if (QuantLib::ext::shared_ptr<YoYCapFloorHelper> h =
                QuantLib::ext::dynamic_pointer_cast<YoYCapFloorHelper>(ci)) {
            if (!yoyCapFloorEngine) {
                yoyCapFloorEngine =
                    QuantLib::ext::make_shared<AnalyticJyYoYCapFloorEngine>(*model_, modelIdx, indexIsInterpolated);
            }
            h->setPricingEngine(yoyCapFloorEngine);
            continue;
        }

        if (QuantLib::ext::shared_ptr<YoYSwapHelper> h = QuantLib::ext::dynamic_pointer_cast<YoYSwapHelper>(ci)) {
            // Here we need to attach the coupon pricer to all the YoY coupons and then the generic discounting swap
            // engine to the helper.
            if (!yoyCouponPricer) {
                yoyCouponPricer = QuantLib::ext::make_shared<JyYoYInflationCouponPricer>(*model_, modelIdx);

                Size irIdx = model_->ccyIndex(model_->infjy(modelIdx)->currency());
                auto yts = model_->irlgm1f(irIdx)->termStructure();
                yoySwapEngine = QuantLib::ext::make_shared<DiscountingSwapEngine>(yts);
            }

            const auto& yoyLeg = h->yoySwap()->yoyLeg();
            for (const auto& cf : yoyLeg) {
                if (auto yoyCoupon = QuantLib::ext::dynamic_pointer_cast<YoYInflationCoupon>(cf))
                    yoyCoupon->setPricer(yoyCouponPricer);
            }

            h->setPricingEngine(yoySwapEngine);
            continue;
        }

        QL_FAIL("Only CPI cap floors, YoY cap floors and YoY swaps are supported for JY calibration.");
    }

    DLOG("Finished setting pricing engines on JY calibration instruments.");
}

} // namespace data
} // namespace ore
