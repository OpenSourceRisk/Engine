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

/*! \file portfolio/builders/commodityapo.hpp
\brief Engine builder for commodity average price options
\ingroup builders
*/

#pragma once

#include <ored/utilities/basicparsers.hpp>
#include <ored/portfolio/builders/commodityapomodelbuilder.hpp>

#include <ored/portfolio/builders/cachingenginebuilder.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/utilities/marketdata.hpp>

#include <qle/pricingengines/commodityapoengine.hpp>

namespace ore {
namespace data {

//! Engine builder base class for Commodity Average Price Options
/*! Pricing engines are cached by currency and underlying name
-
\ingroup builders
*/
class CommodityApoBaseEngineBuilder
    : public CachingPricingEngineBuilder<string, const Currency&, const string&, const string&, const string&,
                                         const QuantLib::ext::shared_ptr<QuantExt::CommodityAveragePriceOption>&> {
public:
    CommodityApoBaseEngineBuilder(const std::string& model, const std::string& engine,
                                  const std::set<std::string>& tradeTypes)
        : CachingEngineBuilder(model, engine, tradeTypes) {}

protected:
    std::string keyImpl(const Currency& ccy, const std::string& discountCurveName, const string& name, const string& id,
                        const QuantLib::ext::shared_ptr<QuantExt::CommodityAveragePriceOption>&) override {
        return id + "/" + name + "/" + ccy.code() + "/" + discountCurveName;
    }
};

//! Analytical Engine builder for Commodity Average Price Options
/*! Pricing engines are cached by currency and underlying name
-
\ingroup builders
*/
class CommodityApoAnalyticalEngineBuilder : public CommodityApoBaseEngineBuilder {
public:
    CommodityApoAnalyticalEngineBuilder()
        : CommodityApoBaseEngineBuilder("Black", "AnalyticalApproximation", {"CommodityAveragePriceOption"}) {}

protected:
    QuantLib::ext::shared_ptr<QuantLib::PricingEngine>
    engineImpl(const Currency& ccy, const std::string& discountCurveName, const string& name, const string& id,
               const QuantLib::ext::shared_ptr<QuantExt::CommodityAveragePriceOption>& apo) override {

        Handle<QuantLib::BlackVolTermStructure> vol =
            market_->commodityVolatility(name, configuration(MarketContext::pricing));
        Handle<YieldTermStructure> yts = discountCurveName.empty()
            ? market_->discountCurve(ccy.code(), configuration(MarketContext::pricing))
            : indexOrYieldCurve(market_, discountCurveName, configuration(MarketContext::pricing));

        Real beta = parseReal(engineParameter("beta", {name}, false, "0.0"));

        QuantLib::DiffusionModelType modelType = QuantLib::DiffusionModelType::AsInputVolatilityType;
        Real displacement = 0.0;
        auto volTypeStr = this->modelParameter("Volatility", {name}, false, "AsInputVolatilityType");
        boost::to_lower(volTypeStr);
        auto displacementStr = this->modelParameter("Displacement", {name}, false, "0.0");
        if (volTypeStr == "lognormal") {
            modelType = QuantLib::DiffusionModelType::Black;
        } else if (volTypeStr == "shiftedlognormal") {
            modelType = QuantLib::DiffusionModelType::Black;
            displacement = parseReal(displacementStr);
        } else if (volTypeStr == "normal")
            modelType = QuantLib::DiffusionModelType::Bachelier;
        else
            modelType = QuantLib::DiffusionModelType::AsInputVolatilityType;


        bool dontCalibrate = false;
        if (auto g = globalParameters_.find("Calibrate"); g != globalParameters_.end()) {
            dontCalibrate = !parseBool(g->second);
        }

        auto modelBuilder = QuantLib::ext::make_shared<CommodityApoModelBuilder>(yts, vol, apo, dontCalibrate);
        engineFactory()->modelBuilders().insert(std::make_pair(id, modelBuilder));

        return QuantLib::ext::make_shared<QuantExt::CommodityAveragePriceOptionAnalyticalEngine>(
            yts, modelBuilder->model(), beta, modelType, displacement);
    };
};

//! Monte Carlo Engine builder for Commodity Average Price Options
/*! Pricing engines are cached by currency and underlying name
-
\ingroup builders
*/
class CommodityApoMonteCarloEngineBuilder : public CommodityApoBaseEngineBuilder {
public:
    CommodityApoMonteCarloEngineBuilder()
        : CommodityApoBaseEngineBuilder("Black", "MonteCarlo",
                                        {"CommodityAveragePriceOption", "CommodityAveragePriceBarrierOption"}) {}

protected:
    QuantLib::ext::shared_ptr<QuantLib::PricingEngine>
    engineImpl(const Currency& ccy, const std::string& discountCurveName, const string& name, const string& id,
               const QuantLib::ext::shared_ptr<QuantExt::CommodityAveragePriceOption>& apo) override {

        Handle<QuantLib::BlackVolTermStructure> vol =
            market_->commodityVolatility(name, configuration(MarketContext::pricing));

        QL_REQUIRE(vol->volType() == QuantLib::VolatilityType::ShiftedLognormal &&
                       QuantLib::close_enough(vol->shift(), 0.0),
                   "CommodityApoMonteCarloEngineBuilder: currently only lognormal vols are supported");

        Handle<YieldTermStructure> yts = discountCurveName.empty()
            ? market_->discountCurve(ccy.code(), configuration(MarketContext::pricing))
            : indexOrYieldCurve(market_, discountCurveName, configuration(MarketContext::pricing));

        Size samples = 10000;
        auto param = engineParameters_.find("samples");
        if (param != engineParameters_.end())
            samples = parseInteger(param->second);
        else {
            ALOG("Missing engine parameter 'samples' for " << model() << " " << EngineBuilder::engine()
                                                           << ", using default value " << samples);
        }

        Real beta = 0;
        param = engineParameters_.find("beta");
        if (param != engineParameters_.end())
            beta = parseReal(param->second);
        else {
            ALOG("Missing engine parameter 'beta' for " << model() << " " << EngineBuilder::engine()
                                                        << ", using default value " << beta);
        }

        bool dontCalibrate = false;
        if (auto g = globalParameters_.find("Calibrate"); g != globalParameters_.end()) {
            dontCalibrate = !parseBool(g->second);
        }

        auto modelBuilder = QuantLib::ext::make_shared<CommodityApoModelBuilder>(yts, vol, apo, dontCalibrate);
        engineFactory()->modelBuilders().insert(std::make_pair(id, modelBuilder));

        return QuantLib::ext::make_shared<QuantExt::CommodityAveragePriceOptionMonteCarloEngine>(yts, modelBuilder->model(),
                                                                                         samples, beta);
    };
};

} // namespace data
} // namespace ore
