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

/*! \file portfolio/builders/forwardbond.hpp
    \brief Engine builder for forward bonds
    \ingroup builders
*/

#pragma once

#include <ored/portfolio/builders/cachingenginebuilder.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/portfolio/structuredtradeerror.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/marketdata.hpp>
#include <ored/utilities/to_string.hpp>

#include <qle/instruments/impliedbondspread.hpp>
#include <qle/pricingengines/discountingforwardbondengine.hpp>
#include <qle/pricingengines/discountingriskybondengine.hpp>
#include <qle/indexes/fxindex.hpp>

#include <ql/termstructures/yield/zerospreadedtermstructure.hpp>

#include <boost/make_shared.hpp>

namespace ore {
namespace data {

class FwdBondEngineBuilder
    : public CachingPricingEngineBuilder<string, const string&, const Currency&, const string&, const string&,
                                         const string&, const string&, const string&, const string&, const bool,
                                         const double, const Currency&> {
protected:
    FwdBondEngineBuilder(const std::string& model, const std::string& engine)
        : CachingEngineBuilder(model, engine, {"ForwardBond"}) {}

    virtual string keyImpl(const string& id, const Currency& ccy, const string& bondspreadId,
                           const std::string& discountCurveName, const string& creditCurveId, const string& securityId,
                           const string& referenceCurveId, const string& incomeCurveId, const bool dirty,
                           const double cf = Real(), const Currency& settlementCcy = Currency()) override {

        // TODO: review this part - what does this do?
        // id is _not_ part of the key
        std::string returnString = ccy.code() + "_" + discountCurveName + "_" + creditCurveId + "_" + bondspreadId +
                                   "_" + securityId + "_" + referenceCurveId + "_" + incomeCurveId + "_" + 
                                   (settlementCcy.empty() ? std::string("NONE") : settlementCcy.code());

        return returnString;
    }

protected:
    struct Curves {
        Handle<YieldTermStructure> referenceCurve_;
        Handle<Quote> bondSpread_;
        Handle<YieldTermStructure> spreadedReferenceCurve_;
        Handle<YieldTermStructure> discountCurve_;
        Handle<Quote> contractSpread_;
        Handle<YieldTermStructure> incomeCurve_;
        Handle<Quote> conversionFactor_;
        // not used in AMC yet
        Handle<DefaultProbabilityTermStructure> dpts_;
        Handle<Quote> recovery_;

        // Handle cross-currency settlement
        Handle<YieldTermStructure> settlementDiscountCurve_;
        Handle<QuantExt::FxIndex> fxForwardCurve_;

    };

    FwdBondEngineBuilder::Curves getCurves(const string& id, const Currency& ccy, const string& bondspreadId,
                                           const std::string& discountCurveName, const string& creditCurveId,
                                           const string& securityId, const string& referenceCurveId,
                                           const string& incomeCurveId, const bool dirty, const double cf = Real(),
                                           const Currency& settlementCcy = Currency());
};

class DiscountingForwardBondEngineBuilder : public FwdBondEngineBuilder {
public:
    DiscountingForwardBondEngineBuilder()
        : FwdBondEngineBuilder("DiscountedCashflows", "DiscountingForwardBondEngine") {}

protected:
    virtual QuantLib::ext::shared_ptr<PricingEngine>
    engineImpl(const string& id, const Currency& ccy, const string& bondspreadId, const std::string& discountCurveName,
               const string& creditCurveId, const string& securityId, const string& referenceCurveId,
               const string& incomeCurveId, const bool dirty, const double cf = Real(),
               const Currency& settlementCcy = Currency()) override {

        auto curves = getCurves(id, ccy, bondspreadId, discountCurveName, creditCurveId, securityId, referenceCurveId,
                                incomeCurveId, dirty, cf, settlementCcy);

        return QuantLib::ext::make_shared<QuantExt::DiscountingForwardBondEngine>(curves.discountCurve_, curves.dpts_,
                                                                                  curves.conversionFactor_, curves.settlementDiscountCurve_,
                                                                                  curves.fxForwardCurve_);
    }
};

class CamAmcFwdBondEngineBuilder : public FwdBondEngineBuilder {
public:
    CamAmcFwdBondEngineBuilder(const QuantLib::ext::shared_ptr<QuantExt::CrossAssetModel>& cam,
                               const std::vector<Date>& simulationDates, const std::vector<Date>& stickyCloseOutDates)
        : FwdBondEngineBuilder("CrossAssetModel", "AMC"), cam_(cam), simulationDates_(simulationDates),
          stickyCloseOutDates_(stickyCloseOutDates) {}

protected:
    // the pricing engine depends on the ccy only, can use the caching from SwapEngineBuilderBase
    virtual QuantLib::ext::shared_ptr<PricingEngine>
    engineImpl(const string& id, const Currency& ccy, const string& bondspreadId, const std::string& discountCurveName,
               const string& creditCurveId, const string& securityId, const string& referenceCurveId,
               const string& incomeCurveId, const bool dirty, const double cf = Real(),
               const Currency& settlementCcy = Currency()) override;

private:
    QuantLib::ext::shared_ptr<PricingEngine>
    buildMcEngine(const QuantLib::ext::shared_ptr<QuantExt::LGM>& lgm, const Handle<YieldTermStructure>& discountCurve,
                  const std::vector<Date>& simulationDates, const std::vector<Size>& externalModelIndices,
                  const Handle<YieldTermStructure>& incomeCurve,
                  const Handle<YieldTermStructure>& discountContractCurve, const Handle<Quote>& conversionFactor);
    const QuantLib::ext::shared_ptr<QuantExt::CrossAssetModel> cam_;
    const std::vector<Date> simulationDates_;
    const std::vector<Date> stickyCloseOutDates_;
};

} // namespace data
} // namespace ore
