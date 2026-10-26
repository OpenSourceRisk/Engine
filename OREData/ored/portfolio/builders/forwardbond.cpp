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

#include <ored/portfolio/builders/forwardbond.hpp>
#include <qle/termstructures/creditcurve.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/utilities/log.hpp>

#include <qle/pricingengines/mclgmfwdbondengine.hpp>
#include <qle/models/projectedcrossassetmodel.hpp>

namespace ore {
namespace data {

using namespace QuantLib;
using namespace QuantExt;

FwdBondEngineBuilder::Curves FwdBondEngineBuilder::getCurves(const string& id, const Currency& ccy,
                                                             const string& bondspreadId,
                                                             const std::string& discountCurveName,
                                                             const string& creditCurveId, const string& securityId,
                                                             const string& referenceCurveId,
                                                             const string& incomeCurveId, const bool dirty,
                                                             const double cf, const Currency& settlementCcy) {
    FwdBondEngineBuilder::Curves curves;
    // for discounting underlying bond make use of reference curve
    curves.referenceCurve_ = referenceCurveId.empty()
                          ? market_->discountCurve(ccy.code(), configuration(MarketContext::pricing))
                          : indexOrYieldCurve(market_, referenceCurveId, configuration(MarketContext::pricing));

    // include bond spread, if any
    try {
        curves.bondSpread_ = market_->securitySpread(bondspreadId, configuration(MarketContext::pricing));
    } catch (...) {
        curves.bondSpread_ = Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(0.0));
    }

    // include spread
    curves.spreadedReferenceCurve_ = Handle<YieldTermStructure>(
        QuantLib::ext::make_shared<ZeroSpreadedTermStructure>(curves.referenceCurve_, curves.bondSpread_));

    // income curve, fallback reference curve (w/o spread)
    curves.incomeCurve_ = market_->yieldCurve(incomeCurveId.empty() ? referenceCurveId : incomeCurveId,
                                             configuration(MarketContext::pricing));

    bool spreadOnIncome = parseBool(engineParameter("SpreadOnIncomeCurve", {}, false, "false"));

    if (spreadOnIncome) {
        curves.incomeCurve_ = Handle<YieldTermStructure>(
            QuantLib::ext::make_shared<ZeroSpreadedTermStructure>(curves.incomeCurve_, curves.bondSpread_));
    }

    // to discount the forward contract, might be a OIS curve
    curves.discountCurve_ = discountCurveName.empty()
                               ? market_->discountCurve(ccy.code(), configuration(MarketContext::pricing))
                               : indexOrYieldCurve(market_, discountCurveName, configuration(MarketContext::pricing));
    // if forward bond is non-deliverable adjust discount curve as per settlement currency
    if (!settlementCcy.empty() && settlementCcy != ccy) {
        curves.discountCurve_ =
            market_->discountCurve(settlementCcy.code(), configuration(MarketContext::pricing));
        DLOG("Non-Deliverable Forward Bond quotes in " << ccy.code() << " but settling in " << settlementCcy.code())
    }
    try {
        curves.conversionFactor_ = market_->conversionFactor(securityId, configuration(MarketContext::pricing));
        DLOG("Security ID " << id << " using market conversion factor of " << curves.conversionFactor_->value());
    } catch (...) {
        if (cf != Real()) { // this is the derived conversion factor (bondfuture)
            curves.conversionFactor_ = Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(cf));
            DLOG("Security ID " << id << " using derived conversion factor of " << curves.conversionFactor_->value())
        } else {
            curves.conversionFactor_ = Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(1.0));
            DLOG("Security ID " << id << " using non conversion factor of " << curves.conversionFactor_->value())
        }
    }
    if (dirty && curves.conversionFactor_->value() != 1.0)
        WLOG("Security ID " << id << " using a conversion factor " << curves.conversionFactor_->value() << " although settlement is dirty.")

    // credit curve may not always be used. If credit curve ID is empty proceed without it
    if (!creditCurveId.empty()){
        curves.dpts_ =
            securitySpecificCreditCurve(market_, securityId, creditCurveId, configuration(MarketContext::pricing))
                ->curve();
    } else {
        curves.dpts_ = Handle<DefaultProbabilityTermStructure>();
    }

    try {
        curves.recovery_ = market_->recoveryRate(securityId, configuration(MarketContext::pricing));
    } catch (...) {
        // otherwise fall back on curve recovery
        WLOG("security specific recovery rate not found for security ID "
             << securityId << ", falling back on the recovery rate for credit curve Id " << creditCurveId);
        if (!creditCurveId.empty())
            curves.recovery_ = market_->recoveryRate(creditCurveId, configuration(MarketContext::pricing));
    }
    return curves;
};

QuantLib::ext::shared_ptr<PricingEngine> CamAmcFwdBondEngineBuilder::buildMcEngine(
    const QuantLib::ext::shared_ptr<LGM>& lgm, const Handle<YieldTermStructure>& discountCurve,
    const std::vector<Date>& simulationDates, const std::vector<Size>& externalModelIndices,
    const Handle<YieldTermStructure>& incomeCurve, const Handle<YieldTermStructure>& contractCurve, const Handle<Quote>& conversionFactor) {

    return QuantLib::ext::make_shared<QuantExt::McLgmFwdBondEngine>(
        lgm, parseSequenceType(engineParameter("Training.Sequence")),
        parseSequenceType(engineParameter("Pricing.Sequence")), parseInteger(engineParameter("Training.Samples")),
        parseInteger(engineParameter("Pricing.Samples")), parseInteger(engineParameter("Training.Seed")),
        parseInteger(engineParameter("Pricing.Seed")), parseInteger(engineParameter("Training.BasisFunctionOrder")),
        parsePolynomType(engineParameter("Training.BasisFunction")),
        parseSobolBrownianGeneratorOrdering(engineParameter("BrownianBridgeOrdering")),
        parseSobolRsgDirectionIntegers(engineParameter("SobolDirectionIntegers")), discountCurve, incomeCurve,
        contractCurve, conversionFactor, simulationDates, stickyCloseOutDates_, externalModelIndices,
        parseBool(engineParameter("MinObsDate")),
        parseRegressorModel(engineParameter("RegressorModel", {}, false, "Simple")),
        parseRealOrNull(engineParameter("RegressionVarianceCutoff", {}, false, std::string())),
        parseBool(engineParameter("RecalibrateOnStickyCloseOutDates", {}, false, "false")),
        parseBool(engineParameter("ReevaluateExerciseInStickyRun", {}, false, "false")),
        parseInteger(engineParameter("CashflowGeneration.OnCpnMaxSimTimes", {}, false, "1")),
        parsePeriod(engineParameter("CashflowGeneration.OnCpnAddSimTimesCutoff", {}, false, "0D")),
        parseInteger(engineParameter("Regression.MaxSimTimesIR", {}, false, "0")),
        parseInteger(engineParameter("Regression.MaxSimTimesFX", {}, false, "0")),
        parseInteger(engineParameter("Regression.MaxSimTimesEQ", {}, false, "0")),
        parseVarGroupMode(engineParameter("Regression.VarGroupMode", {}, false, "Global")),
        parseMarketPriceOfRiskMode(engineParameter("Regression.MarketPriceOfRiskMode", {}, false, "NumeraireChange")));
}

QuantLib::ext::shared_ptr<PricingEngine>
CamAmcFwdBondEngineBuilder::engineImpl(const string& id, const Currency& ccy, const string& contractId,
                                       const string& discountCurveName, const string& creditCurveId,
                                       const string& securityId, const string& referenceCurveId,
                                       const string& incomeCurveId, const bool dirty, const double cf,
                                       const Currency& settlementCcy) {

    DLOG("Building AMC Fwd Bond engine for ccy " << ccy << " (from externally given CAM)");

    std::vector<Size> externalModelIndices;
    Handle<CrossAssetModel> model(getProjectedCrossAssetModel(
        cam_, {std::make_pair(CrossAssetModel::AssetType::IR, cam_->ccyIndex(ccy))}, externalModelIndices));

    auto curves = getCurves(id, ccy, contractId, discountCurveName, creditCurveId, securityId, referenceCurveId,
                            incomeCurveId, dirty, cf, settlementCcy);

    return buildMcEngine(model->lgm(0), curves.spreadedReferenceCurve_, simulationDates_, externalModelIndices,
                         curves.incomeCurve_, curves.discountCurve_, curves.conversionFactor_);
}

} // namespace data
} // namespace ore
