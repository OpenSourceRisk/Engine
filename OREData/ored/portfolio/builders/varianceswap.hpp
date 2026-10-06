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

/*! \file ored/portfolio/builders/varianceswap.hpp
    \brief variance swap engine builder
    \ingroup builders
*/

#pragma once

#include <ored/portfolio/builders/cachingenginebuilder.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/utilities/conventionparsers.hpp>
#include <ored/utilities/modelparsers.hpp>

#include <ql/processes/blackscholesprocess.hpp>
#include <ql/index.hpp>

#include <string>

namespace ore {
namespace data {
using namespace std;
using namespace QuantLib;

//! Base engine builder for Variance Swaps
class VarSwapEngineBuilderBase : public ore::data::CachingPricingEngineBuilder<string, const string&, const Currency&,
                                                                               const AssetClass&, const MomentType&> {
public:
    VarSwapEngineBuilderBase(const string& model, const string& engine,
                             const set<string>& products = {"EquityVarianceSwap", "FxVarianceSwap",
                                                            "CommodityVarianceSwap"})
        : CachingEngineBuilder(model, engine, products) {}

protected:
    string keyImpl(const string& underlyingName, const Currency& ccy, const AssetClass& assetClassUnderlying,
                   const MomentType& momentType) override;

    //! build the underlying index and its process
    void buildUnderlyingIndexAndProcess(const string& underlyingName, const Currency& ccy,
                                        const AssetClass& assetClassUnderlying,
                                        QuantLib::ext::shared_ptr<GeneralizedBlackScholesProcess>& gbsp,
                                        QuantLib::ext::shared_ptr<Index>& index);

    Handle<QuantExt::GenericHestonModel>
    buildHestonModel(const string& underlyingName,
                     const QuantLib::ext::shared_ptr<GeneralizedBlackScholesProcess>& gbsp);
};

//! Replication Engine Builder for Variance Swaps
/*! Pricing engines are cached by equity/currency

    \ingroup builders
 */
class VarSwapReplicationEngineBuilder : public VarSwapEngineBuilderBase {
public:
    VarSwapReplicationEngineBuilder()
        : VarSwapEngineBuilderBase("BlackScholesMerton", "ReplicatingVarianceSwapEngine") {}

protected:
    virtual QuantLib::ext::shared_ptr<PricingEngine> engineImpl(const string& underlyingName, const Currency& ccy,
                                                                const AssetClass& assetClassUnderlying,
                                                                const MomentType& momentType) override;
};

//! Analytical Heston Engine Builder for Variance Swaps
/*! Pricing engines are cached by equity/currency

    \ingroup builders
 */
class VarSwapHestonEngineBuilder : public VarSwapEngineBuilderBase {
public:
    VarSwapHestonEngineBuilder()
        : VarSwapEngineBuilderBase("Heston", "AnalyticalHestonVarianceSwapEngine") {}

protected:
    virtual QuantLib::ext::shared_ptr<PricingEngine> engineImpl(const string& underlyingName, const Currency& ccy,
                                                                const AssetClass& assetClassUnderlying,
                                                                const MomentType& momentType) override;
};

class VarCapFloorFatoneEngineBuilder : public VarSwapEngineBuilderBase {
public:
    VarCapFloorFatoneEngineBuilder()
        : VarSwapEngineBuilderBase("Heston", "FatoneVarianceCapFloorEngine",
                                   {"EquityVarianceCapFloor", "FxVarianceCapFloor", "CommodityVarianceCapFloor"}) {}

protected:
    virtual QuantLib::ext::shared_ptr<PricingEngine> engineImpl(const string& underlyingName, const Currency& ccy,
                                                                const AssetClass& assetClassUnderlying,
                                                                const MomentType& momentType) override;
};

class VarSwapScriptedEngineBuilder : public DelegatingEngineBuilder {
public:
    VarSwapScriptedEngineBuilder()
        : DelegatingEngineBuilder("ScriptedTrade", "ScriptedTrade", {
            "EquityVarianceSwap", "FxVarianceSwap", "CommodityVarianceSwap",
            "EquityVarianceCapFloor", "FxVarianceCapFloor", "CommodityVarianceCapFloor",
            "EquityCappedFlooredVarianceSwap", "FxCappedFlooredVarianceSwap", "CommodityCappedFlooredVarianceSwap"}) {}

    QuantLib::ext::shared_ptr<ore::data::Trade> build(const Trade* trade, const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) override;

    std::string effectiveTradeType() const override { return "ScriptedTrade"; }
};

} // namespace data
} // namespace ore
