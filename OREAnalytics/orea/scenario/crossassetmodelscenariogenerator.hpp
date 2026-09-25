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

/*! \file scenario/crossassetmodelscenariogenerator.hpp
    \brief Scenario generation using cross asset model paths
    \ingroup scenario
*/

#pragma once

#include <orea/engine/pathdata.hpp>
#include <orea/scenario/scenariofactory.hpp>
#include <orea/scenario/scenariogenerator.hpp>
#include <orea/scenario/scenariosimmarket.hpp>
#include <orea/scenario/scenariosimmarketparameters.hpp>
#include <ored/marketdata/market.hpp>
#include <ored/utilities/dategrid.hpp>

#include <qle/methods/multipathgeneratorbase.hpp>
#include <qle/models/cirppimplieddefaulttermstructure.hpp>
#include <qle/models/crossassetmodel.hpp>
#include <qle/models/crossassetmodelimpliedeqvoltermstructure.hpp>
#include <qle/models/crossassetmodelimpliedfxvoltermstructure.hpp>
#include <qle/models/crossassetmodelimpliedswaptionvoltermstructure.hpp>
#include <qle/models/dkimpliedyoyinflationtermstructure.hpp>
#include <qle/models/dkimpliedzeroinflationtermstructure.hpp>
#include <qle/models/jyimpliedyoyinflationtermstructure.hpp>
#include <qle/models/jyimpliedzeroinflationtermstructure.hpp>
#include <qle/models/lgmimplieddefaulttermstructure.hpp>
#include <qle/models/modelimpliedyieldtermstructure.hpp>
#include <qle/models/modelimpliedpricetermstructure.hpp>
#include <qle/time/futureexpirycalculator.hpp>

namespace ore {
namespace analytics {
using namespace data;
using namespace QuantLib;
using namespace QuantExt;

//! Scenario Generator using cross asset model paths
/*!
  The generator expects
  - a calibrated model,
  - an associated multi path generator (i.e. providing paths for all factors
    of the model ordered as described in the model),
  - the configuration of market curves to be simulated
  - a simulation date grid that starts in the future, i.e. does not include today's date
  - the associated time grid including t=0

  \ingroup scenario
 */
class CrossAssetModelScenarioGenerator : public ScenarioPathGenerator {
public:
    //! Constructor
    CrossAssetModelScenarioGenerator(QuantLib::Handle<QuantExt::CrossAssetModel> model,
                                     QuantLib::ext::shared_ptr<QuantExt::MultiPathGeneratorBase> multiPathGenerator,
                                     QuantLib::ext::shared_ptr<ScenarioSimMarketParameters> simMarketConfig,
                                     QuantLib::Date today, QuantLib::ext::shared_ptr<DateGrid> grid,
                                     QuantLib::ext::shared_ptr<ore::data::Market> initMarket,
                                     const std::string& configuration = Market::defaultConfiguration,
                                     const std::string& amcPathDataOutput = std::string(),
                                     QuantLib::Size samples = QuantLib::Null<QuantLib::Size>());
    //! Default destructor
    ~CrossAssetModelScenarioGenerator() {};
    std::vector<QuantLib::ext::shared_ptr<Scenario>> nextPath() override;
    void reset() override;
    long timing() const override { return timing_; }

private:
    void init();
    QuantLib::Handle<QuantExt::CrossAssetModel> model_;
    QuantLib::ext::shared_ptr<QuantExt::MultiPathGeneratorBase> pathGenerator_;
    QuantLib::ext::shared_ptr<ScenarioFactory> scenarioFactory_;
    QuantLib::ext::shared_ptr<ScenarioSimMarketParameters> simMarketConfig_;
    QuantLib::ext::shared_ptr<ore::data::Market> initMarket_;
    const std::string configuration_;
    std::string amcPathDataOutput_;
    // generated data
    bool initialized_ = false;
    std::vector<QuantLib::ext::shared_ptr<QuantExt::CrossAssetModelImpliedFxVolTermStructure>> fxVols_;
    std::vector<QuantLib::ext::shared_ptr<QuantExt::CrossAssetModelImpliedEqVolTermStructure>> eqVols_;
    std::vector<QuantLib::ext::shared_ptr<QuantExt::CrossAssetModelImpliedSwaptionVolTermStructure>> swaptionVols_;
    std::vector<std::vector<std::vector<double>>> time_dsc_, time_idx_, time_yc_;
    std::vector<std::vector<Period>> ten_efc_, ten_zinf_, ten_yinf_, ten_dfc_;
    std::vector<CommodityScenarioCurvePillars> ten_com_;
    // Save the expiry calculators, since those have a cache and we want to avoid to recalc the expiries for each path
    std::map<Size, QuantLib::ext::shared_ptr<QuantExt::FutureContinuationIndexExpiryCalculator>> comExpiryCalculators_;
    std::vector<bool> modelCcyRelevant_;
    Size n_ccy_, n_fx_, n_eq_, n_inf_, n_cr_, n_indices_, n_curves_, n_com_, n_crstates_, n_survivalweights_, n_states_;

    vector<QuantLib::ext::shared_ptr<QuantExt::ModelImpliedYieldTermStructure>> curves_, fwdCurves_, yieldCurves_;
    vector<QuantLib::ext::shared_ptr<QuantExt::ModelImpliedPriceTermStructure>> comCurves_;
    vector<QuantLib::ext::shared_ptr<IborIndex>> indices_;
    std::vector<Size> indexCcyIdx_, yieldCurveCcyIndex_;
    vector<string> zeroInflationIndex_, yoyInflationIndex_;
    vector<tuple<Size, Size, CrossAssetModel::ModelType, QuantLib::ext::shared_ptr<ZeroInflationModelTermStructure>, std::string>>
        zeroInfCurves_;
    vector<tuple<Size, Size, CrossAssetModel::ModelType, QuantLib::ext::shared_ptr<YoYInflationModelTermStructure>, std::string>>
        yoyInfCurves_;
    vector<QuantLib::ext::shared_ptr<QuantExt::LgmImpliedDefaultTermStructure>> lgmDefaultCurves_;
    vector<QuantLib::ext::shared_ptr<QuantExt::CirppImpliedDefaultTermStructure>> cirppDefaultCurves_;
    vector<QuantLib::ext::shared_ptr<QuantExt::CreditCurve>> survivalWeightsDefaultCurves_;
    PathData pathData_;
    Size currentSample_ = 0;
    Size totalSamples_;
    std::vector<Size> gridIndexInPath_;
    QuantLib::ext::shared_ptr<DateGrid> dateGrid_;
    long timing_ = 0;
};

} // namespace analytics
} // namespace ore
