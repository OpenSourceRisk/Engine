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

#include <orea/engine/observationmode.hpp>
#include <qle/termstructures/creditvolcurve.hpp>
#include <qle/termstructures/creditcurve.hpp>
#include <ored/configuration/capfloorvolcurveconfig.hpp>
#include <ored/configuration/cdsvolcurveconfig.hpp>
#include <ored/configuration/commodityvolcurveconfig.hpp>
#include <ored/configuration/equitycurveconfig.hpp>
#include <ored/configuration/equityvolcurveconfig.hpp>
#include <ored/configuration/fxvolcurveconfig.hpp>
#include <orea/scenario/deltascenario.hpp>
#include <orea/scenario/scenariosimmarket.hpp>
#include <orea/scenario/scenarioutilities.hpp>
#include <orea/scenario/simplescenario.hpp>

#include <ored/configuration/conventions.hpp>
#include <ored/configuration/inflationcurveconfig.hpp>
#include <ored/marketdata/curvespecparser.hpp>
#include <ored/marketdata/structuredcurveerror.hpp>
#include <ored/portfolio/bondutils.hpp>
#include <ored/utilities/indexnametranslator.hpp>
#include <ored/utilities/marketdata.hpp>
#include <ored/utilities/indexparser.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/parsers.hpp>
#include <ored/utilities/to_string.hpp>

#include <qle/indexes/fallbackiborindex.hpp>
#include <qle/indexes/fallbackovernightindex.hpp>
#include <qle/indexes/inflationindexobserver.hpp>
#include <qle/indexes/inflationindexwrapper.hpp>
#include <qle/instruments/makeoiscapfloor.hpp>
#include <qle/quotes/derivedquote.hpp>
#include <qle/quotes/compositevectorquote.hpp>
#include <qle/termstructures/blackinvertedvoltermstructure.hpp>
#include <qle/termstructures/blackvariancecurve3.hpp>
#include <qle/termstructures/blackvariancesurfacestddevs.hpp>
#include <qle/termstructures/blackvolconstantspread.hpp>
#include <qle/termstructures/commoditybasispricecurvewrapper.hpp>
#include <qle/termstructures/credit/basecorrelationstructure.hpp>
#include <qle/termstructures/credit/spreadedbasecorrelationcurve.hpp>
#include <qle/termstructures/dynamicblackvoltermstructure.hpp>
#include <qle/termstructures/dynamiccpivolatilitystructure.hpp>
#include <qle/termstructures/dynamicoptionletvolatilitystructure.hpp>
#include <qle/termstructures/dynamicswaptionvolmatrix.hpp>
#include <qle/termstructures/dynamicyoyoptionletvolatilitystructure.hpp>
#include <qle/termstructures/flatcorrelation.hpp>
#include <qle/termstructures/interpolatedcorrelationcurve.hpp>
#include <qle/termstructures/interpolatedcpivolatilitysurface.hpp>
#include <qle/termstructures/interpolateddiscountcurve.hpp>
#include <qle/termstructures/interpolateddiscountcurve2.hpp>
#include <qle/termstructures/pricecurve.hpp>
#include <qle/termstructures/pricetermstructureadapter.hpp>
#include <qle/termstructures/proxyswaptionvolatility.hpp>
#include <qle/termstructures/sabrstrippedoptionletadapter.hpp>
#include <qle/termstructures/spreadedblackvolatilitycurve.hpp>
#include <qle/termstructures/spreadedblackvolatilitysurfacemoneyness.hpp>
#include <qle/termstructures/spreadedcorrelationcurve.hpp>
#include <qle/termstructures/spreadedcpivolatilitysurface.hpp>
#include <qle/termstructures/spreadeddiscountcurve.hpp>
#include <qle/termstructures/spreadedinflationcurve.hpp>
#include <qle/termstructures/spreadedoptionletvolatility2.hpp>
#include <qle/termstructures/spreadedpricetermstructure.hpp>
#include <qle/termstructures/spreadedsurvivalprobabilitytermstructure.hpp>
#include <qle/termstructures/spreadedswaptionvolatility.hpp>
#include <qle/termstructures/spreadedyoyvolsurface.hpp>
#include <qle/termstructures/strippedoptionletadapter.hpp>
#include <qle/termstructures/strippedoptionletbasebumped.hpp>
#include <qle/termstructures/strippedyoyinflationoptionletvol.hpp>
#include <qle/termstructures/survivalprobabilitycurve.hpp>
#include <qle/termstructures/swaptionsabrcube.hpp>
#include <qle/termstructures/swaptionvolatilityconverter.hpp>
#include <qle/termstructures/swaptionvolconstantspread.hpp>
#include <qle/termstructures/swaptionvolcube2.hpp>
#include <qle/termstructures/swaptionvolcubewithatm.hpp>
#include <qle/termstructures/yoyinflationcurveobservermoving.hpp>
#include <qle/termstructures/zeroinflationcurveobservermoving.hpp>

#include <ql/instruments/makecapfloor.hpp>
#include <ql/math/interpolations/loginterpolation.hpp>
#include <ql/math/interpolations/forwardflatinterpolation.hpp>
#include <ql/termstructures/credit/interpolatedsurvivalprobabilitycurve.hpp>
#include <ql/termstructures/defaulttermstructure.hpp>
#include <ql/termstructures/volatility/capfloor/capfloortermvolatilitystructure.hpp>
#include <ql/termstructures/volatility/capfloor/capfloortermvolsurface.hpp>
#include <ql/termstructures/volatility/equityfx/blackvariancecurve.hpp>
#include <ql/termstructures/volatility/equityfx/blackvoltermstructure.hpp>
#include <ql/termstructures/volatility/optionlet/strippedoptionlet.hpp>
#include <ql/termstructures/volatility/optionlet/strippedoptionletadapter.hpp>
#include <ql/termstructures/volatility/swaption/swaptionconstantvol.hpp>
#include <ql/termstructures/volatility/swaption/swaptionvolcube.hpp>
#include <ql/termstructures/volatility/swaption/swaptionvolmatrix.hpp>
#include <ql/termstructures/volatility/swaption/swaptionvolstructure.hpp>
#include <ql/termstructures/yield/discountcurve.hpp>
#include <ql/time/calendars/target.hpp>
#include <ql/time/calendars/weekendsonly.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>
#include <ql/time/daycounters/actualactual.hpp>
#include <ql/quotes/compositequote.hpp>
#include <ql/quotes/derivedquote.hpp>

#include <boost/algorithm/string.hpp>
#include <boost/graph/adjacency_list.hpp>
#include <boost/graph/topological_sort.hpp>
#include <boost/timer/timer.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace ore::data;
using namespace std;

// Ease notation in places below.
using QuoteVec = vector<Handle<Quote>>;
using QuoteMatrix = vector<QuoteVec>;
using ValueVec = vector<Real>;
using ValueMatrix = vector<ValueVec>;

namespace {

using namespace ore::analytics;

// Utility function that is in catch blocks below
void processException(const std::exception& e, const string& curveId = "",
    RiskFactorKey::KeyType keyType = RiskFactorKey::KeyType::None, const bool simDataWritten = false) {

    string curve;
    if (keyType != RiskFactorKey::KeyType::None)
        curve = to_string(keyType) + "/";
    curve += curveId;

    string message = "skipping this object in scenario sim market";
    if (!curve.empty()) {
        message += " (scenario data was ";
        if (!simDataWritten)
            message += "not ";
        message += "written for this object.)";
    }

    string exceptionMessage = e.what();

    // We do not log a structured curve error message, if the exception message indicates that the problem
    // already occurred in the initial market. In this case we have already logged a structured error there.
    if (exceptionMessage.starts_with("did not find object ")) {
        ALOG("CurveID: " << curve << ": " << message << ": " << exceptionMessage);
    } else {
        StructuredCurveErrorMessage(curve, message, exceptionMessage).log();
    }
}

using SabrSettings = SabrStrippedOptionletAdapterBase::Settings;

template <typename TimeInterpolator>
bool createSabrAdapter(
    RelinkableHandle<OptionletVolatilityStructure> rhOvs,
    ext::shared_ptr<QuantLib::StrippedOptionletBase> optionlet,
    const QuoteVec& bumpQuotes,
    const vector<Time>& bumpTimes,
    ext::shared_ptr<OptionletVolatilityStructure> initMktOvs,
    const string& name,
    const ext::shared_ptr<IborIndex>& index,
    const Period& rateCompPeriod,
    ext::optional<SabrSettings> sabrSettings)
{
    QL_REQUIRE(initMktOvs, "createSabrAdapter: initial market optionlet is null in for name " << name);
    if (auto sabr = ext::dynamic_pointer_cast<SabrStrippedOptionletAdapter<TimeInterpolator>>(initMktOvs)) {

        auto baseVol = sabr->optionletBase();
        QL_REQUIRE(baseVol, "createSabrAdapter: base optionlet is null for name " << name);

        SabrStrippedOptionletAdapterBase::ModelParamData modelParameters;
        if (!optionlet) {
            // If optionlet is not provided, the intention is to take the initial market SABR's StrippedOptionletBase 
            // and use it to create a new StrippedOptionletBase with bumps. Its structure will match the initial market
            // SABR's StrippedOptionletBase, so we can use its initial model parameters directly.
            optionlet = ext::make_shared<StrippedOptionletBaseBumped>(baseVol, bumpQuotes, bumpTimes);
            modelParameters = sabr->initialModelParameters();
        } else {
            // If optionlet is provided, it can be a completely new set of optionlet quotes configured via SSM option 
            // tenors. We therefore need to populate the initial model parameters for the new optionlet's fixing times.
            // We map them to the last available data in the initial market SABR's initialModelParameters.
            const auto& baseFixingTimes = baseVol->optionletFixingTimes();
            const auto& fixingTimes = optionlet->optionletFixingTimes();
            const auto& initialModelParameters = sabr->initialModelParameters();
            auto nModelParams = initialModelParameters.size();
            if (nModelParams > 1) {
                for (const auto& fixingTime : fixingTimes) {
                    auto it = std::upper_bound(baseFixingTimes.begin(), baseFixingTimes.end(), fixingTime);
                    if (it != baseFixingTimes.begin())
                        --it;
                    Size idx = std::distance(baseFixingTimes.begin(), it);
                    QL_REQUIRE(idx < nModelParams, "createSabrAdapter: index, " << idx << ", into initial market"
                        " optionlet fixing times does not align with number of parameters " << nModelParams <<
                        " for name " << name);
                    modelParameters.push_back(initialModelParameters[idx]);
                }
            } else if (nModelParams == 1) {
                modelParameters.push_back(initialModelParameters[0]);
            }
        }

        // Create our SSM SABR surface.
        auto ssmSabr = ext::make_shared<SabrStrippedOptionletAdapter<TimeInterpolator>>(optionlet, sabr->modelVariant(),
            TimeInterpolator(), sabr->volatilityType(), sabr->displacement(), sabr->modelDisplacement(),
            modelParameters, sabr->maxCalibrationAttempts(), sabr->exitEarlyErrorThreshold(),
            sabr->maxAcceptableError(), index, rateCompPeriod, sabr->residualCorrection(), sabrSettings);

        // Trigger calibration and then amend parameters for response to updates.
        using PVPC = QuantExt::ParametricVolatility::ParameterCalibration;
        SabrParametricVolatility::SliceParamInfo sspi {
            {Null<Real>(), PVPC::Implied}, // alpha implied.
            {Null<Real>(), PVPC::Fixed},   // beta fixed at its initially calibrated value on each slice.
            {Null<Real>(), PVPC::Fixed},   // nu fixed at its initially calibrated value on each slice.
            {Null<Real>(), PVPC::Fixed},   // rho fixed at its initially calibrated value on each slice.
        };
        ssmSabr->amendModelParameters(sspi);

        // Update the SSM optionlet volatility structure handle.
        rhOvs.linkTo(ssmSabr);

        return true;
    }
    return false;
}

template <class... TimeInterpolators>
bool tryCreateSabrAdapter(
    RelinkableHandle<OptionletVolatilityStructure> rhOvs,
    ext::shared_ptr<QuantLib::StrippedOptionletBase> optionlet,
    const QuoteVec& bumpQuotes,
    const vector<Time>& bumpTimes,
    ext::shared_ptr<OptionletVolatilityStructure> initMktOvs,
    const string& name,
    const ext::shared_ptr<IborIndex>& index,
    const Period& rateCompPeriod,
    ext::optional<SabrSettings> sabrSettings)
{
    return (createSabrAdapter<TimeInterpolators>(rhOvs, optionlet, bumpQuotes, bumpTimes, initMktOvs, name,
        index, rateCompPeriod, sabrSettings) || ...);
}

// Helper function to sort and check uniqueness. Can be used below with strikes or expiries for example.
template <class T, class Equal = std::equal_to<T>>
void sortCheckUnique(vector<T>& values, const std::string& msgPrefix, const std::string& name, Equal eq = Equal()) {
    QL_REQUIRE(!values.empty(), msgPrefix << " for " << name << " should have at least one element.");
    std::sort(values.begin(), values.end());
    auto it = std::unique(values.begin(), values.end(), eq);
    QL_REQUIRE(it == values.end(), msgPrefix << " for " << name << " should be unique.");
}

//! Helper function to extract tenors from curve if no sim tenors are given
vector<Period> simTenorsFromPriceCurve(const Handle<PriceTermStructure>& initialCurve, const Date& asof) {

    vector<Period> simulationTenors;
    const vector<Date> pillarDates = initialCurve->pillarDates();
    simulationTenors.reserve(pillarDates.size());
    for (const Date& pillarDate : pillarDates) {
        QL_REQUIRE(pillarDate >= asof, "Curve pillar date (" << io::iso_date(pillarDate)
            << ") must be after as of (" << io::iso_date(asof) << ").");
        simulationTenors.emplace_back(pillarDate - asof, Days);
    }
    return simulationTenors;
}

template <class Interpolator>
ext::shared_ptr<PriceTermStructure> makePriceCurve(const vector<Period>& tenors, const QuoteVec& quotes,
    const DayCounter& dayCounter, const Currency& currency) {
    return ext::make_shared<QuantExt::InterpolatedPriceCurve<Interpolator>>(tenors, quotes, dayCounter, currency);
}

ext::shared_ptr<PriceTermStructure> makeInterpolatedPriceCurve(const vector<Period>& tenors,
    const QuoteVec& quotes, const DayCounter& dayCounter, const Currency& currency, const string& interpolation) {

    if (interpolation == "Linear" || interpolation == "LinearFlat")
        return makePriceCurve<QuantExt::LinearFlat>(tenors, quotes, dayCounter, currency);
    else if (interpolation == "Cubic" || interpolation == "CubicFlat")
        return makePriceCurve<QuantExt::CubicFlat>(tenors, quotes, dayCounter, currency);
    else if (interpolation == "BackwardFlat")
        return makePriceCurve<QuantLib::BackwardFlat>(tenors, quotes, dayCounter, currency);
    else if (interpolation == "ForwardFlat")
        return makePriceCurve<QuantLib::ForwardFlat>(tenors, quotes, dayCounter, currency);
    else if (interpolation == "LogLinear")
        return makePriceCurve<QuantLib::LogLinear>(tenors, quotes, dayCounter, currency);
    else if (interpolation == "LogLinearFlat")
        return makePriceCurve<QuantExt::LogLinearFlat>(tenors, quotes, dayCounter, currency);
    else
        QL_FAIL("makeInterpolatedPriceCurve: interpolation '" << interpolation << "' not recognised.");
}

void checkDayCounterConsistency(const string& curveId, const DayCounter& initDc, const DayCounter& ssmDc) {
    if (initDc != ssmDc) {
        string initDcName = initDc.empty() ? "(empty)" : initDc.name();
        string ssmDcName = ssmDc.empty() ? "(empty)" : ssmDc.name();
        ALOG("inconsistent day counters: when using spreaded curves in scenario sim market, the init curve day counter"
            "(" + initDcName + ") should be equal to the ssm day counter (" + ssmDcName + "), continuing anyway, "
            "please consider fixing this in either the initial market or ssm configuration");
    }
}

// Helpers for makeYieldCurve below.
template <class Curve>
typename Curve::Interpolation parseInterpolation(const string& interpolation) {
    if (interpolation == "LogLinear")
        return Curve::Interpolation::logLinear;
    if (interpolation == "LogCubic")
        return Curve::Interpolation::logCubic;
    if (interpolation == "LinearZero")
        return Curve::Interpolation::linearZero;
    QL_FAIL("ScenarioSimMarket: curve interpolation '" << interpolation << "' not recognised.");
}

template <class Curve>
typename Curve::Extrapolation parseExtrapolation(const string& extrapolation) {
    if (extrapolation == "FlatZero")
        return Curve::Extrapolation::flatZero;
    if (extrapolation == "FlatFwd")
        return Curve::Extrapolation::flatFwd;
    QL_FAIL("ScenarioSimMarket: curve extrapolation '" << extrapolation << "' not recognised.");
}

ext::shared_ptr<YieldTermStructure> makeYieldCurve(const string& curveId, bool spreaded,
    const Handle<YieldTermStructure>& initMarketTs, const vector<Real>& yieldCurveTimes,
    const QuoteVec& quotes, const DayCounter& dc, const Calendar& cal, const string& interpolation,
    const string& extrapolation, YieldCurveRollDown yieldCurveRollDown, bool allowExtrapolation = false) {

    ext::shared_ptr<YieldTermStructure> yts;

    if (ObservationMode::instance().mode() == ObservationMode::Mode::Unregister && !spreaded) {
        using Curve = QuantExt::InterpolatedDiscountCurve;
        yts = ext::make_shared<Curve>(yieldCurveTimes, quotes, 0, cal, dc, parseInterpolation<Curve>(interpolation),
            parseExtrapolation<Curve>(extrapolation));
    } else if (spreaded) {
        using Curve = QuantExt::SpreadedDiscountCurve;
        checkDayCounterConsistency(curveId, initMarketTs->dayCounter(), dc);
        yts = ext::make_shared<Curve>(initMarketTs, yieldCurveTimes, quotes,
            parseInterpolation<Curve>(interpolation), parseExtrapolation<Curve>(extrapolation), yieldCurveRollDown);
        yts->setAdjustReferenceDate(false);
    } else {
        using Curve = QuantExt::InterpolatedDiscountCurve2;
        yts = ext::make_shared<Curve>(yieldCurveTimes, quotes, dc, parseInterpolation<Curve>(interpolation),
            parseExtrapolation<Curve>(extrapolation));
        yts->setAdjustReferenceDate(false);
    }

    if (allowExtrapolation)
        yts->enableExtrapolation();

    return yts;
}

// Helper that given a set of index names, `names`, returns a vector where the rfr index names on which other index 
// names depend come first. Ordering overnight indices first, as in previous code versions, is not enough since we can 
// have things like EONIA being a fallback depending on ESTER.
vector<string> dependentRfrIndicesFirst(const set<string>& names, const Date& asof,
    const ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig) {

    // The vector of index names to be reordered below.
    vector<string> indexNames(names.begin(), names.end());

    // If we do not have an Ibor fallback config, can do nothing and so leave index names in existing order.
    if (!iborFallbackConfig)
        return indexNames;

    // If any IR index `name` in `names` has been replaced, add its rfr index name to `rfrNames`.
    set<string> rfrNames;
    for (const string& name : names) {
        if (iborFallbackConfig->isIndexReplaced(name, asof)) {
            try {
                const auto& fallbackData = iborFallbackConfig->fallbackData(name);
                rfrNames.insert(fallbackData.rfrIndex);
            } catch (const std::exception&) {
                WLOG("ScenarioSimMarket: IR index " << name << " has been replaced as of " << io::iso_date(asof)
                    << " but the fallback configuration does not have an entry for it. There will be an error when "
                    "processing the IR index in scenario sim market.");
            }
        }
    }

    // Reorder `indexNames` putting the rfr names on which other index names depend first.
    std::ranges::partition(indexNames, [&rfrNames](const string& name) { return rfrNames.contains(name); });

    return indexNames;
}

// Helper that given a set of commodity curve names, `names`, orders them based on dependencies using the same logic 
// that is used in ScenarioSimMarket::createCommodityCurve below.
vector<string> orderCommodityCurves(const set<string>& names, const ext::shared_ptr<Market>& initMarket,
    const string& configuration) {

    // Boost graph typedefs:
    //   - Vertex is simply a commodity curve name.
    //   - Want a directed graph where vertices are commodity curve names and there is an edge from B to A if commodity 
    //     curve A depends on commodity curve B. Thus dependencies precede their dependants in a topological ordering.
    struct VertexData {
        string crvName;
    };
    using Graph = boost::adjacency_list<boost::vecS, boost::vecS, boost::directedS, VertexData>;
    using Vertex = boost::graph_traits<Graph>::vertex_descriptor;

    // Implementation.
    Graph graph;

    // Mapping from commodity curve name to vertex descriptor for vertices in the graph.
    std::unordered_map<std::string, Vertex> mpVertices;

    // Create vertices for all commodity curve names.
    for (const string& name : names) {
        Vertex v = boost::add_vertex(graph);
        graph[v].crvName = name;
        mpVertices.emplace(name, v);
    }

    // Determine if commodity curve `name` depends on some other commodity curve `baseName`. If so add an edge from 
    // `baseName` to `name`.
    for (const string& name : names) {
        try {
            auto pts = initMarket->commodityPriceCurve(name, configuration);
            if (auto basisPts = ext::dynamic_pointer_cast<QuantExt::CommodityBasisPriceTermStructure>(*pts)) {
                const auto& baseIndex = basisPts->baseIndex();
                string baseName = baseIndex->underlyingName();

                auto itBaseVertex = mpVertices.find(baseName);
                if (itBaseVertex == mpVertices.end()) {
                    WLOG("ScenarioSimMarket: commodity curve " << name << " depends on " << baseName << " but it is "
                        "not in the list of SSM commodity curves. There will be an error building it.");
                    continue;
                }
                boost::add_edge(itBaseVertex->second, mpVertices.at(name), graph);
            }
        } catch (const std::exception& e) {
            WLOG("ScenarioSimMarket: there was an exception while processing commodity curve " << name
                << " to determine build order in SSM. There may be an error building it. Exception was: " << e.what());
        }
    }

    // Topological sort with check for cycles.
    vector<Vertex> sortedVertices;
    try {
        boost::topological_sort(graph, std::back_inserter(sortedVertices));
    } catch (const boost::not_a_dag&) {
        WLOG("ScenarioSimMarket: circular dependency detected while determining commodity curve build order in SSM. "
            "Using original ordering but there will be an error building some of the curves.");
        return vector<string>(names.begin(), names.end());
    }

    // boost::topological_sort() with a back inserter produces reverse topological order,
    // so reverse it to obtain dependencies before dependants.
    vector<string> result;
    result.reserve(sortedVertices.size());
    for (auto it = sortedVertices.rbegin(); it != sortedVertices.rend(); ++it) {
        result.push_back(graph[*it].crvName);
    }

    return result;
}

// Helper to create SSM SABR swaption model parameters from initial market SABR swaption model parameters.
// If `optionTenors` or `underlyingTenors` configured in SSM parameters are not in the initial market's SABR cube model 
// parameters, we map them to the last available tenor in initial market's SABR cube model parameters.
SwaptionSabrCube::ModelParamData createSsmSabrParamData(const SwaptionSabrCube::ModelParamData& initMpd,
    const vector<Period>& optionTenors, const vector<Period>& underlyingTenors) {

    if (initMpd.empty())
        return {};

    // Set of option tenors and underlying lengths configured in the SSM parameters.
    set<Period> ssmOptionTenors(optionTenors.begin(), optionTenors.end());
    set<Period> ssmUnderlyingTenors(underlyingTenors.begin(), underlyingTenors.end());

    // Set of option tenors and underlying lengths in the initial market's SABR cube model parameters.
    set<Period> initMpdOptionTenors;
    set<Period> initMpdUnderlyingTenors;
    for (const auto& [key, _] : initMpd) {
        initMpdOptionTenors.insert(key.first);
        initMpdUnderlyingTenors.insert(key.second);
    }

    // If they are equal, can just return the initial market's model parameters.
    if (ssmOptionTenors == initMpdOptionTenors && ssmUnderlyingTenors == initMpdUnderlyingTenors)
        return initMpd;

    // If not equal, we need to map the SSM option tenors and underlying lengths to the last available tenor in the
    // initial market's SABR cube model parameters.
    SwaptionSabrCube::ModelParamData ssmMpd;
    for (const auto& optionTenor : optionTenors) {

        auto optionIt = initMpdOptionTenors.upper_bound(optionTenor);
        if (optionIt != initMpdOptionTenors.begin())
            --optionIt;

        for (const auto& underlyingTenor : underlyingTenors) {

                                    if (parameters->fxUseMoneyness(name)) { // moneyness
                                        if (useSpreadedTermStructures_) {
                                            fxVolCurve = QuantLib::ext::make_shared<
                                                SpreadedBlackVolatilitySurfaceMoneynessForward>(
                                                Handle<BlackVolTermStructure>(wrapper), spot, times,
                                                parameters->fxVolMoneyness(name), quotes,
                                                Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(spot->value())),
                                                initForTS, initDomTS, forTS, domTS, stickyStrike,
                                                parseDecayMode(parameters->fxVolDecayMode()));
                                            fxVolCurve->setAdjustReferenceDate(false);
                                        } else {
                                            fxVolCurve =
                                                QuantLib::ext::make_shared<BlackVarianceSurfaceMoneynessForward>(
                                                    cal, spot, times, parameters->fxVolStdDevs(name), quotes, dc,
                                                    fxInd->sourceCurve(), fxInd->targetCurve(), stickyStrike,
                                                    flatExtrapolation);
                                        }
                                    } else {                                // standard deviations
                                        if (useSpreadedTermStructures_) {
                                            fxVolCurve =
                                                QuantLib::ext::make_shared<SpreadedBlackVolatilitySurfaceStdDevs>(
                                                    Handle<BlackVolTermStructure>(wrapper), spot, times,
                                                    parameters->fxVolStdDevs(name), quotes,
                                                    Handle<Quote>(
                                                        QuantLib::ext::make_shared<SimpleQuote>(spot->value())),
                                                    initForTS, initDomTS, forTS, domTS, stickyStrike,
                                                    parseDecayMode(parameters->fxVolDecayMode()));
                                            fxVolCurve->setAdjustReferenceDate(false);
                                        } else {
                                            fxVolCurve = QuantLib::ext::make_shared<BlackVarianceSurfaceStdDevs>(
                                                cal, spot, times, parameters->fxVolStdDevs(name), quotes, dc,
                                                fxInd.currentLink(), stickyStrike, flatExtrapolation);
                                        }
                                    }
                                }                            
                            } else { // not a surface - case for ATM or simulateATMOnly
                                quotes.resize(1, vector<Handle<Quote>>(m, Handle<Quote>()));
                                // Only need ATM quotes in this case
                                for (Size j = 0; j < m; j++) {
                                    // Index is expires then moneyness.
                                    Size idx = j;
                                    Real f =
                                        spot->value() * initForTS->discount(dates[j]) / initDomTS->discount(dates[j]);
                                    Volatility vol = wrapper->blackVol(dates[j], f);
                                    QuantLib::ext::shared_ptr<SimpleQuote> q(
                                        new SimpleQuote(useSpreadedTermStructures_ ? 0.0 : vol));
                                    simDataTmp.emplace(std::piecewise_construct,
                                                       std::forward_as_tuple(param.first, name, idx),
                                                       std::forward_as_tuple(q));
                                    if (useSpreadedTermStructures_) {
                                        absoluteSimDataTmp.emplace(std::piecewise_construct,
                                                                   std::forward_as_tuple(param.first, name, idx),
                                                                   std::forward_as_tuple(vol));
                                    }
                                    quotes[0][j] = Handle<Quote>(q);
                                }

                                writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name, {times});
                                simDataWritten = true;

                                if (useSpreadedTermStructures_) {
                                    // if simulate atm only is false, we use the ATM slice from the wrapper only
                                    // the smile dynamics is sticky strike here always (if t0 is a surface)
                                    fxVolCurve = QuantLib::ext::make_shared<SpreadedBlackVolatilityCurve>(
                                        Handle<BlackVolTermStructure>(wrapper), times, quotes[0],
                                        !parameters->simulateFxVolATMOnly(),
                                        parseDecayMode(parameters->fxVolDecayMode()));
                                    fxVolCurve->setAdjustReferenceDate(false);
                                } else {
                                    DLOG("ATM FX Vols (BlackVarianceCurve3) for " << name);
                                    QuantLib::ext::shared_ptr<BlackVolTermStructure> atmCurve;
                                    atmCurve = QuantLib::ext::make_shared<BlackVarianceCurve3>(
                                        0, NullCalendar(), wrapper->businessDayConvention(), dc, times, quotes[0], false);
                                    // if we have a surface but are only simulating atm vols we wrap the atm curve and
                                    // the full t0 surface
                                    if (parameters->simulateFxVolATMOnly()) {
                                        DLOG("Simulating FX Vols (FXVolatilityConstantSpread) for " << name);
                                        fxVolCurve = QuantLib::ext::make_shared<BlackVolatilityConstantSpread>(
                                            Handle<BlackVolTermStructure>(atmCurve), wrapper);
                                    } else {
                                        fxVolCurve = atmCurve;
                                    }
                                }
                            }
                            fvh = Handle<BlackVolTermStructure>(fxVolCurve);

                        } else {
                            string decayModeString = parameters->fxVolDecayMode();
                            DLOG("Deterministic FX Vols with decay mode " << decayModeString << " for " << name);
                            ReactionToTimeDecay decayMode = parseDecayMode(decayModeString);

                            // currently only curves (i.e. strike independent) FX volatility structures are
                            // supported, so we use a) the more efficient curve tag and b) a hard coded sticky
                            // strike stickiness, since then no yield term structures and no fx spot are required
                            // that define the ATM level - to be revisited when FX surfaces are supported
                            fvh = Handle<BlackVolTermStructure>(
                                QuantLib::ext::make_shared<QuantExt::DynamicBlackVolTermStructure<tag::curve>>(
                                    wrapper, 0, NullCalendar(), decayMode,
                                    stickyStrike ? StickyStrike : StickyMoneyness));
                        }

                        fvh->setAdjustReferenceDate(false);
                        fvh->enableExtrapolation();
                        fxVols_.insert(make_pair(make_pair(Market::defaultConfiguration, name), fvh));

                        // build inverted surface
                        QL_REQUIRE(name.size() == 6, "Invalid Ccy pair " << name);
                        string reverse = name.substr(3) + name.substr(0, 3);
                        Handle<QuantLib::BlackVolTermStructure> ifvh(
                            QuantLib::ext::make_shared<BlackInvertedVolTermStructure>(fvh));
                        ifvh->enableExtrapolation();
                        fxVols_.insert(make_pair(make_pair(Market::defaultConfiguration, reverse), ifvh));
                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;

            case RiskFactorKey::KeyType::EquityVolatility:
                for (const auto& name : param.second.second) {
                    bool simDataWritten = false;
                    try {
                        Handle<BlackVolTermStructure> wrapper = initMarket->equityVol(name, configuration);
                        Handle<BlackVolTermStructure> evh;

                        bool stickyStrike =
                            parseStickyness(parameters_->equityVolSmileDynamics(name)) == Stickyness::StickyStrike;
                        if (param.second.first) {
                            auto eqCurve = equityCurve(name, Market::defaultConfiguration);
                            Handle<Quote> spot = eqCurve->equitySpot();
                            auto expiries = parameters->equityVolExpiries(name);

                            Size m = expiries.size();
                            vector<vector<Handle<Quote>>> quotes;
                            vector<Time> times(m);
                            vector<Date> dates(m);
                            Calendar cal;
                            if (curveConfigs.hasEquityVolCurveConfig(name)) {
                                auto cfg = curveConfigs.equityVolCurveConfig(name);
                                if (cfg->calendar().empty())
                                    cal = parseCalendar(cfg->ccy());
                                else
                                    cal = parseCalendar(cfg->calendar());
                            }
                            if (cal.empty() || cal == NullCalendar()) {
                                // take the equity curves calendar - this at least ensures fixings align
                                cal = eqCurve->fixingCalendar();
                            }
                            DayCounter dc = wrapper->dayCounter();

                            for (Size k = 0; k < m; k++) {
                                dates[k] = cal.advance(asof_, expiries[k]);
                                times[k] = dc.yearFraction(asof_, dates[k]);
                            }

                            QuantLib::ext::shared_ptr<BlackVolTermStructure> eqVolCurve;

                            if (parameters->equityVolIsSurface(name)) {
                                vector<Real> strikes;
                                strikes = parameters->equityUseMoneyness(name)
                                              ? parameters->equityVolMoneyness(name)
                                              : parameters->equityVolStandardDevs(name);
                                Size n = strikes.size();
                                quotes.resize(n, vector<Handle<Quote>>(m, Handle<Quote>()));

                                if (parameters->equityUseMoneyness(name)) { // moneyness surface
                                    for (Size j = 0; j < m; j++) {
                                        for (Size i = 0; i < n; i++) {
                                            Real mon = strikes[i];
                                            // strike (assuming forward prices)
                                            Real k = eqCurve->forecastFixing(dates[j]) * mon;
                                            Size idx = i * m + j;
                                            Volatility vol = wrapper->blackVol(dates[j], k);
                                            QuantLib::ext::shared_ptr<SimpleQuote> q(
                                                new SimpleQuote(useSpreadedTermStructures_ ? 0.0 : vol));
                                            simDataTmp.emplace(std::piecewise_construct,
                                                               std::forward_as_tuple(param.first, name, idx),
                                                               std::forward_as_tuple(q));
                                            if (useSpreadedTermStructures_) {
                                                absoluteSimDataTmp.emplace(
                                                    std::piecewise_construct,
                                                    std::forward_as_tuple(param.first, name, idx),
                                                    std::forward_as_tuple(vol));
                                            }
                                            quotes[i][j] = Handle<Quote>(q);
                                        }
                                    }
                                    writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name, {strikes, times});
                                    simDataWritten = true;
                                    DLOG("Simulating EQ Vols (BlackVarianceSurfaceMoneyness) for " << name);
                                    
                                    if (useSpreadedTermStructures_) {
                                        eqVolCurve =
                                            QuantLib::ext::make_shared<SpreadedBlackVolatilitySurfaceMoneynessForward>(
                                                Handle<BlackVolTermStructure>(wrapper), spot, times,
                                                parameters->equityVolMoneyness(name), quotes,
                                                Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(spot->value())),
                                                initMarket->equityCurve(name, configuration)->equityDividendCurve(),
                                                initMarket->equityCurve(name, configuration)->equityForecastCurve(),
                                                eqCurve->equityDividendCurve(), eqCurve->equityForecastCurve(),
                                                stickyStrike, parseDecayMode(parameters->equityVolDecayMode()));
                                        eqVolCurve->setAdjustReferenceDate(false);
                                    } else {
                                        eqVolCurve = QuantLib::ext::make_shared<BlackVarianceSurfaceMoneynessForward>(
                                            cal, spot, times, parameters->equityVolMoneyness(name), quotes, dc,
                                            eqCurve->equityDividendCurve(), eqCurve->equityForecastCurve(),
                                            stickyStrike, true);
                                    }
                                    eqVolCurve->enableExtrapolation();

                                } else { // standard deviations surface
                                    // forwards
                                    vector<Real> fwds;
                                    vector<Real> atmVols;
                                    for (Size i = 0; i < expiries.size(); i++) {
                                        auto eqForward = eqCurve->forecastFixing(dates[i]);
                                        fwds.push_back(eqForward);
                                        atmVols.push_back(wrapper->blackVol(dates[i], eqForward));
                                        DLOG("on date " << dates[i] << ": fwd = " << fwds.back()
                                                        << ", atmVol = " << atmVols.back());
                                    }

                                    // interpolations
                                    Interpolation forwardCurve =
                                        Linear().interpolate(times.begin(), times.end(), fwds.begin());
                                    Interpolation atmVolCurve =
                                        Linear().interpolate(times.begin(), times.end(), atmVols.begin());

                                    // populate quotes
                                    vector<vector<Handle<Quote>>> absQuotes(n,
                                                                            vector<Handle<Quote>>(m, Handle<Quote>()));
                                    BlackVarianceSurfaceStdDevs::populateVolMatrix(wrapper, absQuotes, times, strikes,
                                                                                   forwardCurve, atmVolCurve);
                                    if (useSpreadedTermStructures_) {
                                        for (Size i = 0; i < n; ++i)
                                            for (Size j = 0; j < m; ++j)
                                                quotes[i][j] = Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(0.0));
                                    } else {
                                        quotes = absQuotes;
                                    }

                                    // add to simDataTemp
                                    for (Size i = 0; i < m; i++) {
                                        for (Size j = 0; j < n; j++) {
                                            Size idx = j * m + i;
                                            QuantLib::ext::shared_ptr<Quote> q = quotes[j][i].currentLink();
                                            QuantLib::ext::shared_ptr<SimpleQuote> sq =
                                                QuantLib::ext::dynamic_pointer_cast<SimpleQuote>(q);
                                            QL_REQUIRE(sq, "Quote is not a SimpleQuote"); // why do we need this?
                                            simDataTmp.emplace(std::piecewise_construct,
                                                               std::forward_as_tuple(param.first, name, idx),
                                                               std::forward_as_tuple(sq));
                                            if (useSpreadedTermStructures_) {
                                                absoluteSimDataTmp.emplace(
                                                    std::piecewise_construct,
                                                    std::forward_as_tuple(param.first, name, idx),
                                                    std::forward_as_tuple(absQuotes[j][i]->value()));
                                            }
                                        }
                                    }
                                    writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name, {strikes, times});
                                    simDataWritten = true;
                                    bool flatExtrapolation = true; // flat extrapolation of strikes at far ends.
                                    if (useSpreadedTermStructures_) {
                                        eqVolCurve = QuantLib::ext::make_shared<SpreadedBlackVolatilitySurfaceStdDevs>(
                                            Handle<BlackVolTermStructure>(wrapper), spot, times,
                                            parameters->equityVolStandardDevs(name), quotes,
                                            Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(spot->value())),
                                            initMarket->equityCurve(name, configuration)->equityDividendCurve(),
                                            initMarket->equityCurve(name, configuration)->equityForecastCurve(),
                                            eqCurve->equityDividendCurve(), eqCurve->equityForecastCurve(),
                                            stickyStrike, parseDecayMode(parameters->equityVolDecayMode()));
                                        eqVolCurve->setAdjustReferenceDate(false);
                                    } else {
                                        eqVolCurve = QuantLib::ext::make_shared<BlackVarianceSurfaceStdDevs>(
                                            cal, spot, times, parameters->equityVolStandardDevs(name), quotes, dc,
                                            eqCurve.currentLink(), stickyStrike, flatExtrapolation);
                                    }
                                }
                            } else { // not a surface - case for ATM or simulateATMOnly
                                quotes.resize(1, vector<Handle<Quote>>(m, Handle<Quote>()));
                                // Only need ATM quotes in this case
                                for (Size j = 0; j < m; j++) {
                                    // Index is expires then moneyness. TODO: is this the best?
                                    Size idx = j;
                                    auto eqForward = eqCurve->fixing(dates[j]);
                                    Volatility vol = wrapper->blackVol(dates[j], eqForward);
                                    QuantLib::ext::shared_ptr<SimpleQuote> q(
                                        new SimpleQuote(useSpreadedTermStructures_ ? 0.0 : vol));
                                    simDataTmp.emplace(std::piecewise_construct,
                                                       std::forward_as_tuple(param.first, name, idx),
                                                       std::forward_as_tuple(q));
                                    if (useSpreadedTermStructures_) {
                                        absoluteSimDataTmp.emplace(std::piecewise_construct,
                                                                   std::forward_as_tuple(param.first, name, idx),
                                                                   std::forward_as_tuple(vol));
                                    }
                                    quotes[0][j] = Handle<Quote>(q);
                                }

                                writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name, {times});
                                simDataWritten = true;

                                if (useSpreadedTermStructures_) {
                                    // if simulate atm only is false, we use the ATM slice from the wrapper only
                                    // the smile dynamics is sticky strike here always (if t0 is a surface)
                                    eqVolCurve = QuantLib::ext::make_shared<SpreadedBlackVolatilityCurve>(
                                        Handle<BlackVolTermStructure>(wrapper), times, quotes[0],
                                        !parameters->simulateEquityVolATMOnly(),
                                        parseDecayMode(parameters->equityVolDecayMode()));
                                } else {
                                    DLOG("ATM EQ Vols (BlackVarianceCurve3) for " << name);
                                    QuantLib::ext::shared_ptr<BlackVolTermStructure> atmCurve;
                                    atmCurve = QuantLib::ext::make_shared<BlackVarianceCurve3>(0, NullCalendar(),
                                                                                       wrapper->businessDayConvention(),
                                                                                       dc, times, quotes[0], false);
                                    // if we have a surface but are only simulating atm vols we wrap the atm curve and
                                    // the full t0 surface
                                    if (parameters->simulateEquityVolATMOnly()) {
                                        DLOG("Simulating EQ Vols (EquityVolatilityConstantSpread) for " << name);
                                        eqVolCurve = QuantLib::ext::make_shared<BlackVolatilityConstantSpread>(
                                            Handle<BlackVolTermStructure>(atmCurve), wrapper);
                                    } else {
                                        eqVolCurve = atmCurve;
                                    }
                                }
                            }
                            evh = Handle<BlackVolTermStructure>(eqVolCurve);

                        } else {
                            string decayModeString = parameters->equityVolDecayMode();
                            DLOG("Deterministic EQ Vols with decay mode " << decayModeString << " for " << name);
                            ReactionToTimeDecay decayMode = parseDecayMode(decayModeString);

                            // currently only curves (i.e. strike independent) EQ volatility structures are
                            // supported, so we use a) the more efficient curve tag and b) a hard coded sticky
                            // strike stickiness, since then no yield term structures and no EQ spot are required
                            // that define the ATM level - to be revisited when EQ surfaces are supported
                            evh = Handle<BlackVolTermStructure>(
                                QuantLib::ext::make_shared<QuantExt::DynamicBlackVolTermStructure<tag::curve>>(
                                    wrapper, 0, NullCalendar(), decayMode,
                                    stickyStrike ? StickyStrike : StickyMoneyness));
                        }

                        evh->setAdjustReferenceDate(false);
                        if (wrapper->allowsExtrapolation())
                            evh->enableExtrapolation();
                        equityVols_.insert(make_pair(make_pair(Market::defaultConfiguration, name), evh));
                        DLOG("EQ volatility curve built for " << name);
                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;

            case RiskFactorKey::KeyType::BaseCorrelation:
                for (const auto& name : param.second.second) {
                    bool simDataWritten = false;
                    try {
                        Handle<QuantExt::BaseCorrelationTermStructure> wrapper =
                            initMarket->baseCorrelation(name, configuration);
                        if (!param.second.first)
                            baseCorrelations_.insert(make_pair(make_pair(Market::defaultConfiguration, name), wrapper));
                        else {
                            std::vector<Real> times;
                            Size nd = parameters->baseCorrelationDetachmentPoints().size();
                            Size nt = parameters->baseCorrelationTerms().size();
                            vector<vector<Handle<Quote>>> quotes(nd, vector<Handle<Quote>>(nt));
                            vector<Period> terms(nt);
                            vector<double> detachmentPoints(nd);
                            for (Size i = 0; i < nd; ++i) {
                                Real lossLevel = parameters->baseCorrelationDetachmentPoints()[i];
                                detachmentPoints[i] = lossLevel;
                                for (Size j = 0; j < nt; ++j) {
                                    Period term = parameters->baseCorrelationTerms()[j];
                                    if (i == 0)
                                        terms[j] = term;
                                    times.push_back(wrapper->timeFromReference(asof_ + term));
                                    Real bc = wrapper->correlation(asof_ + term, lossLevel, true); // extrapolate
                                    QuantLib::ext::shared_ptr<SimpleQuote> q =
                                        QuantLib::ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : bc);
                                    simDataTmp.emplace(std::piecewise_construct,
                                                       std::forward_as_tuple(param.first, name, i * nt + j),
                                                       std::forward_as_tuple(q));
                                    if (useSpreadedTermStructures_) {
                                        absoluteSimDataTmp.emplace(std::piecewise_construct,
                                                                   std::forward_as_tuple(param.first, name, i * nt + j),
                                                                   std::forward_as_tuple(bc));
                                    }
                                    quotes[i][j] = Handle<Quote>(q);
                                }
                            }

                            writeSimData(
                                simDataTmp, absoluteSimDataTmp, param.first, name,
                                {parameters->baseCorrelationDetachmentPoints(), times});
                            simDataWritten = true;

                            //
                            if (nt == 1) {                           
                                terms.push_back(terms[0] + 1 * terms[0].units()); // arbitrary, but larger than the first term
                                for (Size i = 0; i < nd; ++i)
                                    quotes[i].push_back(quotes[i][0]);
                            }

                            if (nd == 1) {
                                quotes.push_back(vector<Handle<Quote>>(terms.size()));
                                for (Size j = 0; j < terms.size(); ++j)
                                    quotes[1][j] = quotes[0][j];

                                if (detachmentPoints[0] < 1.0 && !QuantLib::close_enough(detachmentPoints[0], 1.0)) {
                                    detachmentPoints.push_back(1.0);
                                } else {
                                    detachmentPoints.insert(detachmentPoints.begin(), 0.01); // arbitrary, but larger than then 0 and less than 1.0
                                }
                            }
                            
                            QuantLib::ext::shared_ptr<QuantExt::BaseCorrelationTermStructure> bcp;
                            if (useSpreadedTermStructures_) {
                                bcp = QuantLib::ext::make_shared<QuantExt::SpreadedBaseCorrelationCurve>(
                                    wrapper, terms, detachmentPoints, quotes);
                                bcp->enableExtrapolation(wrapper->allowsExtrapolation());
                            } else {
                                DayCounter dc = wrapper->dayCounter();
                                bcp = QuantLib::ext::make_shared<InterpolatedBaseCorrelationTermStructure<Bilinear>>(
                                    wrapper->settlementDays(), wrapper->calendar(), wrapper->businessDayConvention(),
                                    terms, detachmentPoints, quotes, dc);

                                bcp->enableExtrapolation(wrapper->allowsExtrapolation());
                            }
                            bcp->setAdjustReferenceDate(false);
                            Handle<QuantExt::BaseCorrelationTermStructure> bch(bcp);
                            baseCorrelations_.insert(make_pair(make_pair(Market::defaultConfiguration, name), bch));
                        }
                        DLOG("Base correlations built for " << name);
                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;

            case RiskFactorKey::KeyType::CPIIndex:
                for (const auto& name : param.second.second) {
                    bool simDataWritten = false;
                    try {
                        DLOG("adding " << name << " base CPI price");

                        Handle<ZeroInflationIndex> zeroInflationIndex =
                            initMarket->zeroInflationIndex(name, configuration);
                        auto zits = zeroInflationIndex->zeroInflationTermStructure();
                        int simLag = simulationLag(zits);
                        Date fixingDate = zits->baseDate();
                        Real baseCPI = zeroInflationIndex->fixing(fixingDate);

                        auto q = QuantLib::ext::make_shared<SimpleQuote>(baseCPI);
                        if(useSpreadedTermStructures_) {
                            auto m = [baseCPI](Real x) { return x * baseCPI; };
                            Handle<InflationIndexObserver> inflObserver(
                                QuantLib::ext::make_shared<InflationIndexObserver>(
                                    zeroInflationIndex,
                                    Handle<Quote>(
                                        QuantLib::ext::make_shared<DerivedQuote<decltype(m)>>(Handle<Quote>(q), m)),
                                    simLag));
                            baseCpis_.insert(make_pair(make_pair(Market::defaultConfiguration, name), inflObserver));
                        } else {
                            Handle<InflationIndexObserver> inflObserver(
                                QuantLib::ext::make_shared<InflationIndexObserver>(zeroInflationIndex, Handle<Quote>(q),
                                                                                   simLag));
                            baseCpis_.insert(make_pair(make_pair(Market::defaultConfiguration, name), inflObserver));
                        }
                        simDataTmp.emplace(std::piecewise_construct, std::forward_as_tuple(param.first, name),
                                           std::forward_as_tuple(q));
                        if(useSpreadedTermStructures_) {
                            absoluteSimDataTmp.emplace(std::piecewise_construct,
                                                       std::forward_as_tuple(param.first, name),
                                                       std::forward_as_tuple(baseCPI));
                        }
                        writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name, {});
                        simDataWritten = true;
                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;

            case RiskFactorKey::KeyType::ZeroInflationCurve:
                for (const auto& name : param.second.second) {
                    bool simDataWritten = false;
                    try {
                        Handle<ZeroInflationIndex> inflationIndex = initMarket->zeroInflationIndex(name, configuration);
                        auto observationLegs = initMarket->zeroInflationObservationLags(name, configuration);
                        QL_REQUIRE(!observationLegs.empty(),
                                   "Zero inflation index " << name << " has no observation legs defined");
                        auto obsLag = observationLegs.rbegin()->second; // take the longest lag as the main lag for simulation,
                        
                        Handle<ZeroInflationTermStructure> inflationTs = inflationIndex->zeroInflationTermStructure();
                        vector<string> keys(parameters->zeroInflationTenors(name).size());

                        Date date0 = inflationTs->baseDate();
                        DayCounter dc = inflationTs->dayCounter();
                        vector<Time> zeroCurveTimes(
                            1, -dc.yearFraction(inflationPeriod(date0, inflationTs->frequency()).first, asof_));
                        vector<Handle<Quote>> quotes;
                        QL_REQUIRE(!parameters->zeroInflationTenors(name).empty(),
                                   "zero inflation tenors must not be empty");
                        QL_REQUIRE(parameters->zeroInflationTenors(name).front() > 0 * Days,
                                   "zero inflation tenors must not include t=0");
                        DLOG("ScenarioSimMarket building zero inflation curve for " << name << " with base date " << date0
                                                                           << " and obs lag " << obsLag);
                        for (auto& tenor : parameters->zeroInflationTenors(name)) {
                            Date inflDate = inflationPeriod(asof_ + tenor - obsLag, inflationTs->frequency()).first;
                            DLOG("ScenarioSimMarket zero inflation curve " << name << " inflation date: " << inflDate);
                            zeroCurveTimes.push_back(dc.yearFraction(asof_, inflDate));
                        }

                        for (Size i = 1; i < zeroCurveTimes.size(); i++) {
                            Real rate = inflationTs->zeroRate(zeroCurveTimes[i]);
                            auto q = QuantLib::ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : rate);
                            if (i == 1) {
                                // add the zero rate at first tenor to the T0 time, to ensure flat interpolation of T1
                                // rate for time t T0 < t < T1
                                quotes.push_back(Handle<Quote>(q));
                            }
                            quotes.push_back(Handle<Quote>(q));
                            simDataTmp.emplace(std::piecewise_construct,
                                               std::forward_as_tuple(param.first, name, i - 1),
                                               std::forward_as_tuple(q));
                            if (useSpreadedTermStructures_)
                                absoluteSimDataTmp.emplace(std::piecewise_construct,
                                                           std::forward_as_tuple(param.first, name, i - 1),
                                                           std::forward_as_tuple(rate));
                            DLOG("ScenarioSimMarket zero inflation curve " << name << " zeroRate[" << i
                                                                           << "]=" << rate);
                        }

                        writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name,
                                     {std::vector<Real>(std::next(zeroCurveTimes.begin(), 1), zeroCurveTimes.end())});
                        simDataWritten = true;
                                                
                        // FIXME: Settlement days set to zero - needed for floating term structure implementation
                        QuantLib::ext::shared_ptr<ZeroInflationTermStructure> zeroCurve;
                        if (useSpreadedTermStructures_) {
                            zeroCurve = QuantLib::ext::make_shared<SpreadedZeroInflationCurve>(inflationTs,
                                                                                               zeroCurveTimes, quotes);
                            zeroCurve->setAdjustReferenceDate(false);
                        } else {
                            int simLag = simulationLag(inflationTs);
                            // Quotes are build with first time to be (baseDate), need to 0 Days tenors here
                            vector<Period> tenors(1, 0 * Days);
                            tenors.insert(tenors.end(), parameters->zeroInflationTenors(name).begin(),
                                          parameters->zeroInflationTenors(name).end());
                            zeroCurve = QuantLib::ext::make_shared<ZeroInflationCurveObserverMoving<Linear>>(
                                0, inflationIndex->fixingCalendar(), dc, simLag, obsLag,
                                inflationTs->frequency(), false, tenors, quotes, inflationTs->seasonality());
                        }

                        Handle<ZeroInflationTermStructure> its(zeroCurve);
                        its->setAdjustReferenceDate(false);
                        its->enableExtrapolation();
                        QuantLib::ext::shared_ptr<ZeroInflationIndex> i =
                            parseZeroInflationIndex(name, Handle<ZeroInflationTermStructure>(its));
                        Handle<ZeroInflationIndex> zh(i);
                        zeroInflationIndices_.insert(make_pair(make_pair(Market::defaultConfiguration, name), zh));
                        zeroInflationObservationLags_.insert(
                            make_pair(make_pair(Market::defaultConfiguration, name), observationLegs));
                        DLOG("building " << name << " zero inflation curve done");
                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;

            case RiskFactorKey::KeyType::ZeroInflationCapFloorVolatility:
                for (const auto& name : param.second.second) {
                    bool simDataWritten = false;
                    try {
                        DLOG("building " << name << " zero inflation cap/floor volatility curve...");
                        Handle<QuantLib::CPIVolatilitySurface> wrapper =
                            initMarket->cpiInflationCapFloorVolatilitySurface(name, configuration);
                        Handle<ZeroInflationIndex> zeroInflationIndex =
                            initMarket->zeroInflationIndex(name, configuration);
                        // LOG("Initial market zero inflation cap/floor volatility type = " <<
                        // wrapper->volatilityType());

                        Handle<QuantLib::CPIVolatilitySurface> hCpiVol;

                        // Check if the risk factor is simulated before adding it
                        if (param.second.first) {
                            DLOG("Simulating zero inflation cap/floor vols for index name " << name);

                            DayCounter dc = wrapper->dayCounter();
                            vector<Period> optionTenors = parameters->zeroInflationCapFloorVolExpiries(name);
                            vector<Date> optionDates(optionTenors.size());
                            vector<Real> strikes = parameters->zeroInflationCapFloorVolStrikes(name);
                            vector<vector<Handle<Quote>>> quotes(
                                optionTenors.size(), vector<Handle<Quote>>(strikes.size(), Handle<Quote>()));
                            for (Size i = 0; i < optionTenors.size(); ++i) {
                                optionDates[i] = wrapper->optionDateFromTenor(optionTenors[i]);
                                for (Size j = 0; j < strikes.size(); ++j) {
                                    Real vol =
                                        wrapper->volatility(optionTenors[i], strikes[j], wrapper->observationLag(),
                                                            wrapper->allowsExtrapolation());
                                    auto q = QuantLib::ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
                                    Size index = i * strikes.size() + j;
                                    simDataTmp.emplace(std::piecewise_construct,
                                                       std::forward_as_tuple(param.first, name, index),
                                                       std::forward_as_tuple(q));
                                    if (useSpreadedTermStructures_) {
                                        absoluteSimDataTmp.emplace(std::piecewise_construct,
                                                                   std::forward_as_tuple(param.first, name, index),
                                                                   std::forward_as_tuple(vol));
                                    }
                                    quotes[i][j] = Handle<Quote>(q);
                                }
                            }

                            std::vector<std::vector<Real>> coordinates(2);
                            for (Size i = 0; i < optionTenors.size(); ++i) {
                                coordinates[0].push_back(
                                    wrapper->timeFromReference(wrapper->optionDateFromTenor(optionTenors[i])));
                            }
                            for (Size j = 0; j < strikes.size(); ++j) {
                                coordinates[1].push_back(strikes[j]);
                            }

                            writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name, coordinates);
                            simDataWritten = true;



                            if (useSpreadedTermStructures_) {
                                auto surface = QuantLib::ext::dynamic_pointer_cast<QuantExt::CPIVolatilitySurface>(wrapper.currentLink());
                                QL_REQUIRE(surface,
                                           "Internal error, todays market should build QuantExt::CPIVolatiltiySurface "
                                           "instead of QuantLib::CPIVolatilitySurface");
                                hCpiVol = Handle<QuantLib::CPIVolatilitySurface>(
                                    QuantLib::ext::make_shared<SpreadedCPIVolatilitySurface>(
                                        Handle<QuantExt::CPIVolatilitySurface>(surface), optionDates, strikes, quotes));
                                hCpiVol->setAdjustReferenceDate(false);
                            } else {
                                auto surface =
                                    QuantLib::ext::dynamic_pointer_cast<QuantExt::CPIVolatilitySurface>(wrapper.currentLink());
                                QL_REQUIRE(surface,
                                           "Internal error, todays market should build QuantExt::CPIVolatiltiySurface "
                                           "instead of QuantLib::CPIVolatilitySurface");
                                hCpiVol = Handle<QuantLib::CPIVolatilitySurface>(
                                    QuantLib::ext::make_shared<InterpolatedCPIVolatilitySurface<Bilinear>>(
                                        optionTenors, strikes, quotes, zeroInflationIndex.currentLink(), false,
                                        wrapper->settlementDays(), wrapper->calendar(),
                                        wrapper->businessDayConvention(), wrapper->dayCounter(),
                                        wrapper->observationLag(), surface->capFloorStartDate(), Bilinear(),
                                        surface->volatilityType(), surface->displacement()));
                            }
                        } else {
                            // string decayModeString = parameters->zeroInflationCapFloorVolDecayMode();
                            // ReactionToTimeDecay decayMode = parseDecayMode(decayModeString);
                            // QuantLib::ext::shared_ptr<CPIVolatilitySurface> cpiVol =
                            //     QuantLib::ext::make_shared<QuantExt::DynamicCPIVolatilitySurface>(*wrapper, decayMode);
                            // hCpiVol = Handle<CPIVolatilitySurface>(cpiVol);#
                            // FIXME
                            hCpiVol = wrapper;
                        }

                        hCpiVol->setAdjustReferenceDate(false);
                        if (wrapper->allowsExtrapolation())
                            hCpiVol->enableExtrapolation();
                        cpiInflationCapFloorVolatilitySurfaces_.emplace(
                            std::piecewise_construct, std::forward_as_tuple(Market::defaultConfiguration, name),
                            std::forward_as_tuple(hCpiVol));

                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;

            case RiskFactorKey::KeyType::YoYInflationCurve:
                for (const auto& name : param.second.second) {
                    bool simDataWritten = false;
                    try {
                        Handle<YoYInflationIndex> yoyInflationIndex =
                            initMarket->yoyInflationIndex(name, configuration);
                        Handle<YoYInflationTermStructure> yoyInflationTs =
                            yoyInflationIndex->yoyInflationTermStructure();
                        vector<string> keys(parameters->yoyInflationTenors(name).size());
                        auto observationLegs = initMarket->yoyInflationObservationLags(name, configuration);
                        QL_REQUIRE(!observationLegs.empty(),
                                   "YoY inflation index " << name << " has no observation legs defined");
                        auto obsLag = observationLegs.rbegin()->second;
                        
                        Date date0 = yoyInflationTs->baseDate();
                        DayCounter dc = yoyInflationTs->dayCounter();
                        
                        vector<Time> yoyCurveTimes(
                            1, -dc.yearFraction(inflationPeriod(date0, yoyInflationTs->frequency()).first, asof_));
                        vector<Handle<Quote>> quotes;
                        QL_REQUIRE(!parameters->yoyInflationTenors(name).empty(),
                                   "yoy inflation tenors must not be empty");
                        QL_REQUIRE(parameters->yoyInflationTenors(name).front() > 0 * Days,
                                   "yoy inflation tenors must not include t=0");

                        for (auto& tenor : parameters->yoyInflationTenors(name)) {
                            Date inflDate = inflationPeriod(asof_ + tenor - obsLag, yoyInflationTs->frequency()).first;
                            yoyCurveTimes.push_back(dc.yearFraction(asof_, inflDate));
                        }

                        for (Size i = 1; i < yoyCurveTimes.size(); i++) {
                            Real rate = yoyInflationTs->yoyRate(yoyCurveTimes[i]);
                            auto q = QuantLib::ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : rate);
                            if (i == 1) {
                                // add the zero rate at first tenor to the T0 time, to ensure flat interpolation of T1
                                // rate for time t T0 < t < T1
                                quotes.push_back(Handle<Quote>(q));
                            }
                            quotes.push_back(Handle<Quote>(q));
                            simDataTmp.emplace(std::piecewise_construct,
                                               std::forward_as_tuple(param.first, name, i - 1),
                                               std::forward_as_tuple(q));
                            if (useSpreadedTermStructures_)
                                absoluteSimDataTmp.emplace(std::piecewise_construct,
                                                           std::forward_as_tuple(param.first, name, i - 1),
                                                           std::forward_as_tuple(rate));
                            DLOG("ScenarioSimMarket yoy inflation curve " << name << " yoyRate[" << i << "]=" << rate);
                        }

                        writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name,
                                     {std::vector<Real>(std::next(yoyCurveTimes.begin(), 1), yoyCurveTimes.end())});
                        simDataWritten = true;
                                                
                        QuantLib::ext::shared_ptr<YoYInflationTermStructure> yoyCurve;
                        // Note this is *not* a floating term structure, it is only suitable for sensi runs
                        // TODO: floating
                        if (useSpreadedTermStructures_) {
                            yoyCurve =
                                QuantLib::ext::make_shared<SpreadedYoYInflationCurve>(yoyInflationTs, yoyCurveTimes, quotes);
                            yoyCurve->setAdjustReferenceDate(false);
                        } else {
                            int simLag = simulationLag(yoyInflationTs);
                            vector<Period> tenors(1, 0 * Days);
                            tenors.insert(tenors.end(), parameters->yoyInflationTenors(name).begin(),
                                          parameters->yoyInflationTenors(name).end());
                            yoyCurve = QuantLib::ext::make_shared<YoYInflationCurveObserverMoving<Linear>>(
                                0, yoyInflationIndex->fixingCalendar(), dc, simLag, obsLag,
                                yoyInflationTs->frequency(), yoyInflationIndex->interpolated(), tenors,
                                quotes, yoyInflationTs->seasonality());
                        }
                        yoyCurve->setAdjustReferenceDate(false);
                        Handle<YoYInflationTermStructure> its(yoyCurve);
                        its->enableExtrapolation();
                        QuantLib::ext::shared_ptr<YoYInflationIndex> i(yoyInflationIndex->clone(its));
                        Handle<YoYInflationIndex> zh(i);
                        yoyInflationIndices_.insert(make_pair(make_pair(Market::defaultConfiguration, name), zh));
                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;

            case RiskFactorKey::KeyType::YoYInflationCapFloorVolatility:
                for (const auto& name : param.second.second) {
                    bool simDataWritten = false;
                    try {
                        DLOG("building " << name << " yoy inflation cap/floor volatility curve...");
                        Handle<QuantExt::YoYOptionletVolatilitySurface> wrapper =
                            initMarket->yoyCapFloorVol(name, configuration);
                        DLOG("Initial market "
                            << name << " yoy inflation cap/floor volatility type = " << wrapper->volatilityType());
                        Handle<QuantExt::YoYOptionletVolatilitySurface> hYoYCapletVol;

                        // Check if the risk factor is simulated before adding it
                        if (param.second.first) {
                            DLOG("Simulating yoy inflation optionlet vols for index name " << name);
                            vector<Period> optionTenors = parameters->yoyInflationCapFloorVolExpiries(name);
                            vector<Date> optionDates(optionTenors.size());
                            vector<Real> strikes = parameters->yoyInflationCapFloorVolStrikes(name);
                            vector<vector<Handle<Quote>>> quotes(
                                optionTenors.size(), vector<Handle<Quote>>(strikes.size(), Handle<Quote>()));
                            for (Size i = 0; i < optionTenors.size(); ++i) {
                                optionDates[i] = wrapper->optionDateFromTenor(optionTenors[i]);
                                for (Size j = 0; j < strikes.size(); ++j) {
                                    Real vol =
                                        wrapper->volatility(optionTenors[i], strikes[j], wrapper->observationLag(),
                                                            wrapper->allowsExtrapolation());
                                    QuantLib::ext::shared_ptr<SimpleQuote> q(
                                        new SimpleQuote(useSpreadedTermStructures_ ? 0.0 : vol));
                                    Size index = i * strikes.size() + j;
                                    simDataTmp.emplace(std::piecewise_construct,
                                                       std::forward_as_tuple(param.first, name, index),
                                                       std::forward_as_tuple(q));
                                    if (useSpreadedTermStructures_) {
                                        absoluteSimDataTmp.emplace(std::piecewise_construct,
                                                                   std::forward_as_tuple(param.first, name, index),
                                                                   std::forward_as_tuple(vol));
                                    }
                                    quotes[i][j] = Handle<Quote>(q);
                                    TLOG("ScenarioSimMarket yoy cf vol " << name << " tenor #" << i << " strike #" << j
                                                                         << " " << vol);
                                }
                            }

                            std::vector<std::vector<Real>> coordinates(2);
                            for (Size i = 0; i < optionTenors.size(); ++i) {
                                coordinates[0].push_back(
                                    wrapper->timeFromReference(wrapper->optionDateFromTenor(optionTenors[i])));
                            }
                            for (Size j = 0; j < strikes.size(); ++j) {
                                coordinates[1].push_back(strikes[j]);
                            }

                            writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name, coordinates);
                            simDataWritten = true;

                            DayCounter dc = wrapper->dayCounter();
                
                            QuantLib::ext::shared_ptr<QuantExt::YoYOptionletVolatilitySurface> yoyoptionletvolsurface;
                            if (useSpreadedTermStructures_) {
                                yoyoptionletvolsurface = QuantLib::ext::make_shared<QuantExt::SpreadedYoYVolatilitySurface>(
                                    wrapper, optionDates, strikes, quotes);
                                yoyoptionletvolsurface->setAdjustReferenceDate(false);
                            } else {
                                yoyoptionletvolsurface = QuantLib::ext::make_shared<StrippedYoYInflationOptionletVol>(
                                    0, wrapper->calendar(), wrapper->businessDayConvention(), dc,
                                    wrapper->observationLag(), wrapper->frequency(), wrapper->indexIsInterpolated(),
                                    optionDates, strikes, quotes, wrapper->volatilityType(), wrapper->displacement());
                            }
                            hYoYCapletVol = Handle<QuantExt::YoYOptionletVolatilitySurface>(yoyoptionletvolsurface);
                        } else {
                            string decayModeString = parameters->yoyInflationCapFloorVolDecayMode();
                            ReactionToTimeDecay decayMode = parseDecayMode(decayModeString);
                            QuantLib::ext::shared_ptr<QuantExt::DynamicYoYOptionletVolatilitySurface> yoyCapletVol =
                                QuantLib::ext::make_shared<QuantExt::DynamicYoYOptionletVolatilitySurface>(*wrapper, decayMode);
                            hYoYCapletVol = Handle<QuantExt::YoYOptionletVolatilitySurface>(yoyCapletVol);
                        }
                        hYoYCapletVol->setAdjustReferenceDate(false);
                        if (wrapper->allowsExtrapolation())
                            hYoYCapletVol->enableExtrapolation();
                        yoyCapFloorVolSurfaces_.emplace(std::piecewise_construct,
                                                        std::forward_as_tuple(Market::defaultConfiguration, name),
                                                        std::forward_as_tuple(hYoYCapletVol));
                        DLOG("Simulation market yoy inflation cap/floor volatility type = "
                            << hYoYCapletVol->volatilityType());
                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;

            case RiskFactorKey::KeyType::CommodityCurve: {

                std::vector<std::string> curveNames;
                std::vector<std::string> basisCurves;
                for (const auto& name : param.second.second) {
                    try {
                        Handle<PriceTermStructure> initialCommodityCurve =
                            initMarket->commodityPriceCurve(name, configuration);
                        QuantLib::ext::shared_ptr<CommodityBasisPriceTermStructure> basisCurve =
                            QuantLib::ext::dynamic_pointer_cast<QuantExt::CommodityBasisPriceTermStructure>(
                                initialCommodityCurve.currentLink());
                        if (basisCurve != nullptr) {
                            basisCurves.push_back(name);
                        } else {
                            curveNames.push_back(name);
                        }
                    } catch (...) {
                        curveNames.push_back(name);
                    }
                }
                curveNames.insert(curveNames.end(), basisCurves.begin(), basisCurves.end());

                for (const auto& name : curveNames) {

                    bool simDataWritten = false;
                    try {
                        DLOG("building commodity curve for " << name);

                        // Time zero initial market commodity curve
                        Handle<PriceTermStructure> initialCommodityCurve =
                            initMarket->commodityPriceCurve(name, configuration);

                        // Default preserves current behaviour of inheriting the T0 curve's own extrapolation
                        // setting; an explicit sim market <Extrapolation> override takes precedence when given.
                        bool allowsExtrapolation = parameters->commodityCurveExtrapolation()
                                                        ? *parameters->commodityCurveExtrapolation()
                                                        : initialCommodityCurve->allowsExtrapolation();

                        // Get the configured simulation tenors. Simulation tenors being empty at this point means
                        // that we wish to use the pillar date points from the t_0 market PriceTermStructure.
                        vector<Period> simulationTenors = parameters->commodityCurveTenors(name);
                        if (simulationTenors.empty()){
                            DLOG("simulation tenors are empty, use pillar dates from T0 curve to build ssm curve.");
                            simulationTenors = simTenorsFromPriceCurve(initialCommodityCurve, asof_);
                            // It isn't great to be updating parameters here. However, actual tenors are requested
                            // downstream from parameters and they need to be populated.
                            parameters->setCommodityCurveTenors(name, simulationTenors);
                        }

                        // Get prices at specified simulation times from time 0 market curve and place in quotes
                        vector<Handle<Quote>> quotes(simulationTenors.size());
                        vector<Real> times;
                        for (Size i = 0; i < simulationTenors.size(); i++) {
                            Date d = asof_ + simulationTenors[i];
                            Real price = initialCommodityCurve->price(d, allowsExtrapolation);
                            times.push_back(initialCommodityCurve->timeFromReference(d));
                            TLOG("Commodity curve: price at " << io::iso_date(d) << " is " << price);
                            // if we simulate the factors and use spreaded ts, the quote should be zero
                            QuantLib::ext::shared_ptr<SimpleQuote> quote = QuantLib::ext::make_shared<SimpleQuote>(
                                param.second.first && useSpreadedTermStructures_ ? 0.0 : price);
                            quotes[i] = Handle<Quote>(quote);

                            // If we are simulating commodities, add the quote to simData_
                            if (param.second.first) {
                                simDataTmp.emplace(piecewise_construct, forward_as_tuple(param.first, name, i),
                                                   forward_as_tuple(quote));
                                if (useSpreadedTermStructures_)
                                    absoluteSimDataTmp.emplace(piecewise_construct,
                                                               forward_as_tuple(param.first, name, i),
                                                               forward_as_tuple(price));
                            }
                        }

                        writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name, {times});
                        simDataWritten = true;
                        QuantLib::ext::shared_ptr<PriceTermStructure> priceCurve;

                        if (param.second.first && useSpreadedTermStructures_) {
                            vector<Real> simulationTimes;
                            for (auto const& t : simulationTenors) {
                                simulationTimes.push_back(
                                    initialCommodityCurve->dayCounter().yearFraction(asof_, asof_ + t));
                            }
                            if (simulationTimes.front() != 0.0) {
                                simulationTimes.insert(simulationTimes.begin(), 0.0);
                                quotes.insert(quotes.begin(), quotes.front());
                            }
                            // Created spreaded commodity price curve if we simulate commodities and spreads should be
                            // used
                            priceCurve = QuantLib::ext::make_shared<SpreadedPriceTermStructure>(
                                initialCommodityCurve, simulationTimes, quotes,
                                parsePriceCurveRollDown(parameters->commodityCurveRollDown()),
                                parameters->commodityCurveInterpolation(name));
                            priceCurve->setAdjustReferenceDate(false);
                        } else {
                            priceCurve = makeInterpolatedPriceCurve(
                                simulationTenors, quotes, initialCommodityCurve->dayCounter(),
                                initialCommodityCurve->currency(), parameters->commodityCurveInterpolation(name));
                        }

                        auto orgBasisCurve =
                            QuantLib::ext::dynamic_pointer_cast<QuantExt::CommodityBasisPriceTermStructure>(
                                initialCommodityCurve.currentLink());

                        Handle<PriceTermStructure> pts;  
                        if (orgBasisCurve == nullptr) {
                            pts = Handle<PriceTermStructure>(priceCurve);
                        } else {
                            auto baseIndex = commodityIndices_.find(
                                {Market::defaultConfiguration, orgBasisCurve->baseIndex()->underlyingName()});
                            QL_REQUIRE(baseIndex != commodityIndices_.end(),
                                       "Internal error in scenariosimmarket: couldn't find underlying base curve '"
                                           << orgBasisCurve->baseIndex()->underlyingName()
                                           << "' while building commodity basis curve '" << name << "'");
                            pts = Handle<PriceTermStructure>(QuantLib::ext::make_shared<CommodityBasisPriceCurveWrapper>(
                                orgBasisCurve, baseIndex->second.currentLink(), priceCurve));
                        } 

                        pts->setAdjustReferenceDate(false);
                        pts->enableExtrapolation(allowsExtrapolation);

                        Handle<CommodityIndex> commIdx(parseCommodityIndex(name, false, pts));
                        commodityIndices_.emplace(piecewise_construct,
                                                  forward_as_tuple(Market::defaultConfiguration, name),
                                                  forward_as_tuple(commIdx));
                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;
            }
            case RiskFactorKey::KeyType::CommodityVolatility:
                for (const auto& name : param.second.second) {
                    bool simDataWritten = false;
                    try {
                        DLOG("building commodity volatility for " << name);
                        
                        QuantLib::ext::shared_ptr<CommodityVolatilityConfig> volConfig;
                        if (curveConfigs.hasCommodityVolatilityConfig(name))
                            volConfig = curveConfigs.commodityVolatilityConfig(name);

                        // Get initial base volatility structure
                        Handle<BlackVolTermStructure> baseVol = initMarket->commodityVolatility(name, configuration);

                        Handle<BlackVolTermStructure> newVol;
                        bool stickyStrike =
                            parseStickyness(parameters_->commodityVolSmileDynamics(name)) == Stickyness::StickyStrike;

                        if (param.second.first) {
                            DLOG("Simulating commodity volatilities for index name " << name
                                                                                 << " with smile dynamics "
                                                                                 << parameters_->commodityVolSmileDynamics(name));
                            // Check and reorg moneyness and/or expiries to simplify subsequent code.
                            vector<Real> moneyness = parameters->commodityVolMoneyness(name);
                            QL_REQUIRE(!moneyness.empty(), "Commodity volatility moneyness for "
                                                               << name << " should have at least one element.");
                            sort(moneyness.begin(), moneyness.end());
                            auto mIt = unique(moneyness.begin(), moneyness.end(),
                                              [](const Real& x, const Real& y) { return close(x, y); });
                            QL_REQUIRE(mIt == moneyness.end(),
                                       "Commodity volatility moneyness values for " << name << " should be unique.");

                            vector<Period> expiries = parameters->commodityVolExpiries(name);
                            QL_REQUIRE(!expiries.empty(), "Commodity volatility expiries for "
                                                              << name << " should have at least one element.");
                            sort(expiries.begin(), expiries.end());
                            auto eIt = unique(expiries.begin(), expiries.end());
                            QL_REQUIRE(eIt == expiries.end(),
                                       "Commodity volatility expiries for " << name << " should be unique.");

                            // Get this scenario simulation market's commodity price curve. An exception is expected
                            // if there is no commodity curve but there is a commodity volatility.
                            // Check if we have a calendar spread vol surface (naming convention:
                            // <name>_CALENDAR_SPREAD_<Offset>)
                            QuantLib::ext::shared_ptr<PriceTermStructure> priceCurve;
                            bool isCalendarSpreadVolSurface = volConfig && volConfig->instrumentType() ==
                                                         MarketDatum::InstrumentType::COMMODITY_CALENDAR_SPREAD_OPTION;
                            if (isCalendarSpreadVolSurface) {
                                DLOG("Commodity volatility surface " << name << " is configured as calendar spread vol surface");
                                priceCurve = getCalendarSpreadPriceCurve(this, name, configuration,
                                    volConfig->calendarSpreadOffset(), volConfig->futureConventionsId());
                            } else {
                                priceCurve = *commodityPriceCurve(name, configuration);
                            }
                            // More than one moneyness implies a surface. If we have a surface, we will build a
                            // forward surface below which requires two yield term structures, one for the commodity
                            // price currency and another that recovers the commodity forward prices. We don't want
                            // the commodity prices changing with changes in the commodity price currency yield curve
                            // so we take a copy here - it will work for sticky strike false also.
                            bool isSurface = moneyness.size() > 1;
                            Handle<YieldTermStructure> yts;
                            Handle<YieldTermStructure> priceYts;

                            if (isSurface) {

                                vector<Date> dates{asof_};
                                vector<Real> dfs{1.0};

                                auto discCurve = discountCurve(priceCurve->currency().code(), configuration);
                                for (const auto& expiry : expiries) {
                                    auto d = asof_ + expiry;
                                    if (d == asof_)
                                        continue;
                                    dates.push_back(d);
                                    dfs.push_back(discCurve->discount(d, true));
                                }

                                auto ytsPtr = QuantLib::ext::make_shared<DiscountCurve>(dates, dfs, discCurve->dayCounter());
                                ytsPtr->enableExtrapolation();
                                yts = Handle<YieldTermStructure>(ytsPtr);
                                priceYts = Handle<YieldTermStructure>(
                                    QuantLib::ext::make_shared<PriceTermStructureAdapter>(priceCurve, ytsPtr));
                                priceYts->enableExtrapolation();
                            }

                            // Create surface of quotes, rows are moneyness, columns are expiries.
                            using QuoteRow = vector<Handle<Quote>>;
                            using QuoteMatrix = vector<QuoteRow>;
                            QuoteMatrix quotes(moneyness.size(), QuoteRow(expiries.size()));

                            // Calculate up front the expiry times, dates and forward prices.
                            vector<Date> expiryDates(expiries.size());
                            vector<Time> expiryTimes(expiries.size());
                            vector<Real> forwards(expiries.size());
                            // TODO: do we want to use the base vol dc or - as elsewhere - a dc specified in the ssm
                            // parameters?
                            DayCounter dayCounter = baseVol->dayCounter();
                            for (Size j = 0; j < expiries.size(); ++j) {
                                Date d = asof_ + expiries[j];
                                expiryDates[j] = d;
                                expiryTimes[j] = dayCounter.yearFraction(asof_, d);
                                forwards[j] = priceCurve->price(d);
                            }

                            // Store the quotes.
                            Size index = 0;
                            for (Size i = 0; i < moneyness.size(); ++i) {
                                for (Size j = 0; j < expiries.size(); ++j) {
                                    Real strike = moneyness[i] * forwards[j];
                                    auto vol = baseVol->blackVol(expiryDates[j], strike);
                                    auto quote =
                                        QuantLib::ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
                                    simDataTmp.emplace(piecewise_construct, forward_as_tuple(param.first, name, index),
                                                       forward_as_tuple(quote));
                                    if (useSpreadedTermStructures_) {
                                        absoluteSimDataTmp.emplace(piecewise_construct,
                                                                   forward_as_tuple(param.first, name, index),
                                                                   forward_as_tuple(vol));
                                    }
                                    quotes[i][j] = Handle<Quote>(quote);
                                    ++index;
                                }
                            }

                            writeSimData(simDataTmp, absoluteSimDataTmp, param.first, name, {moneyness, expiryTimes});
                            simDataWritten = true;

                            // Create volatility structure
                            if (!isSurface) {
                                DLOG("Ssm comm vol for " << name << " uses BlackVarianceCurve3.");
                                if (useSpreadedTermStructures_) {
                                    // if simulate atm only is false, we use the ATM slice from the wrapper only
                                    // the smile dynamics is sticky strike here always (if t0 is a surface)
                                    newVol = Handle<BlackVolTermStructure>(
                                        QuantLib::ext::make_shared<SpreadedBlackVolatilityCurve>(
                                            Handle<BlackVolTermStructure>(baseVol), expiryTimes, quotes[0],
                                            !parameters->simulateCommodityVolATMOnly(),
                                            parseDecayMode(parameters->commodityVolDecayMode())));
                                    newVol->setAdjustReferenceDate(false);
                                } else {
                                    newVol = Handle<BlackVolTermStructure>(QuantLib::ext::make_shared<BlackVarianceCurve3>(
                                        0, NullCalendar(), baseVol->businessDayConvention(), dayCounter, expiryTimes,
                                        quotes[0], false, baseVol->volType(), baseVol->shift()));
                                }
                            } else {
                                DLOG("Ssm comm vol for " << name << " uses BlackVarianceSurfaceMoneynessSpot.");

                                bool flatExtrapMoneyness = true;
                                Handle<Quote> spot(
                                    QuantLib::ext::make_shared<DerivedPriceQuote>(Handle<PriceTermStructure>(priceCurve)));
                                if (useSpreadedTermStructures_) {
                                    // get init market curves to populate sticky ts in vol surface ctor
                                    Handle<YieldTermStructure> initMarketYts =
                                        initMarket->discountCurve(priceCurve->currency().code(), configuration);
                                    QuantLib::ext::shared_ptr<PriceTermStructure> initMarketPriceCurve;
                                    if (isCalendarSpreadVolSurface) {
                                        initMarketPriceCurve =
                                            getCalendarSpreadPriceCurve(initMarket.get(), name, configuration,
                                                volConfig->calendarSpreadOffset(), volConfig->futureConventionsId());
                                    } else {
                                        initMarketPriceCurve = *initMarket->commodityPriceCurve(name, configuration);
                                    }
                                    Handle<YieldTermStructure> initMarketPriceYts(
                                        QuantLib::ext::make_shared<PriceTermStructureAdapter>(initMarketPriceCurve, *initMarketYts));
                                    initMarketPriceYts->enableExtrapolation();
                                    // create vol surface
                                    newVol = Handle<BlackVolTermStructure>(
                                        QuantLib::ext::make_shared<SpreadedBlackVolatilitySurfaceMoneynessForward>(
                                            Handle<BlackVolTermStructure>(baseVol), spot, expiryTimes, moneyness,
                                            quotes, Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(spot->value())),
                                            initMarketPriceYts, initMarketYts, priceYts, yts, stickyStrike));
                                    newVol->setAdjustReferenceDate(false);
                                } else {
                                    newVol = Handle<BlackVolTermStructure>(
                                        QuantLib::ext::make_shared<BlackVarianceSurfaceMoneynessForward>(
                                            baseVol->calendar(), spot, expiryTimes, moneyness, quotes, dayCounter,
                                            priceYts, yts, stickyStrike, flatExtrapMoneyness,
                                            BlackVolTimeExtrapolation::FlatVolatility, baseVol->volType(),
                                            baseVol->shift()),
                                        parseDecayMode(parameters->commodityVolDecayMode()));
                                }
                            }

                        } else {
                            string decayModeString = parameters->commodityVolDecayMode();
                            DLOG("Deterministic commodity volatilities with decay mode " << decayModeString << " for "
                                                                                         << name);
                            ReactionToTimeDecay decayMode = parseDecayMode(decayModeString);
                            // Copy what was done for equity here
                            // May need to revisit when looking at commodity RFE
                            newVol = Handle<BlackVolTermStructure>(
                                QuantLib::ext::make_shared<QuantExt::DynamicBlackVolTermStructure<tag::curve>>(
                                    baseVol, 0, NullCalendar(), decayMode,
                                    stickyStrike ? StickyStrike : StickyMoneyness));
                        }

                        newVol->setAdjustReferenceDate(false);
                        newVol->enableExtrapolation(baseVol->allowsExtrapolation());
                        commodityVols_.emplace(piecewise_construct,
                                               forward_as_tuple(Market::defaultConfiguration, name),
                                               forward_as_tuple(newVol));

                        DLOG("Commodity volatility curve built for " << name);
                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;

            case RiskFactorKey::KeyType::BondFutureVolatility:
                for (const auto& name : param.second.second) {
                    bool simDataWritten = false;
                    try {
                        createBondFutureVol(param.first, name, param.second.first, simDataWritten, bc);
                    } catch (const std::exception& e) {
                        processException(e, name, param.first, simDataWritten);
                        gotException = true;
                    }
                }
                break;

            case RiskFactorKey::KeyType::Correlation:
                for (const auto& name : param.second.second) {
                    bool simDataWritten = false;
                    try {
                        DLOG("Adding correlations for " << name << " from configuration " << configuration);

                        vector<string> tokens = getCorrelationTokens(name);
                        QL_REQUIRE(tokens.size() == 2, "not a valid correlation pair: " << name);
                        pair<string, string> pair = std::make_pair(tokens[0], tokens[1]);

                        QuantLib::ext::shared_ptr<QuantExt::CorrelationTermStructure> corr;
                        Handle<QuantExt::CorrelationTermStructure> baseCorr =
                            initMarket->correlationCurve(pair.first, pair.second, configuration);

                        Handle<QuantExt::CorrelationTermStructure> ch;
                        if (param.second.first) {
                            Size n = parameters->correlationStrikes().size();
                            Size m = parameters->correlationExpiries().size();
                            vector<vector<Handle<Quote>>> quotes(n, vector<Handle<Quote>>(m, Handle<Quote>()));
                            vector<Time> times(m);
                            Calendar cal = baseCorr->calendar();
                            DayCounter dc = baseCorr->dayCounter();
                            
                            for (Size i = 0; i < n; i++) {
                                Real strike = parameters->correlationStrikes()[i];

            ssmMpd.try_emplace(key, initMpd.at(pair{ *optionIt, *underlyingIt }));
        }
    }

    return ssmMpd;
}

} // namespace

namespace ore {
namespace analytics {

void ScenarioSimMarket::writeSimData(map<RiskFactorKey, ext::shared_ptr<SimpleQuote>>& simDataTmp,
    map<RiskFactorKey, Real>& absoluteSimDataTmp, RiskFactorKey::KeyType keyType, const string& name,
    const vector<vector<Real>>& coordinates) {

    simData_.insert(simDataTmp.begin(), simDataTmp.end());
    absoluteSimData_.insert(absoluteSimDataTmp.begin(), absoluteSimDataTmp.end());
    coordinatesData_.insert(std::make_tuple(keyType, name, coordinates));
    simDataTmp.clear();
    absoluteSimDataTmp.clear();
}

void ScenarioSimMarket::validateParameters() const {
    const string& interp = parameters_->interpolation();
    QL_REQUIRE(interp == "LogLinear" || interp == "LinearZero" || interp == "LogCubic", "ScenarioSimMarket: "
        "Interpolation (" << interp << ") must be set to 'LogLinear', 'LinearZero' or 'LogCubic'");

    const string& extrap = parameters_->extrapolation();
    QL_REQUIRE(extrap == "FlatZero" || extrap == "FlatFwd", "ScenarioSimMarket: YieldCurves / Extrapolation ('"
        << extrap << "') must be set to 'FlatZero' or 'FlatFwd'");

    const string& dcExtrap = parameters_->defaultCurveExtrapolation();
    QL_REQUIRE(dcExtrap == "FlatZero" || dcExtrap == "FlatFwd", "ScenarioSimMarket: DefaultCurves / Extrapolation ('"
        << dcExtrap << "') must be set to 'FlatZero' or 'FlatFwd'");
}

ScenarioSimMarket::ScenarioSimMarket(const bool handlePseudoCurrencies)
    : SimMarket(handlePseudoCurrencies), useSpreadedTermStructures_(false), cacheSimData_(false),
      allowPartialScenarios_(false) {}

ScenarioSimMarket::ScenarioSimMarket(const ext::shared_ptr<Market>& initMarket,
    const ext::shared_ptr<ScenarioSimMarketParameters>& parameters, const string& configuration,
    const CurveConfigurations& curveConfigs, const TodaysMarketParameters& todaysMarketParams,
    const bool continueOnError, const bool useSpreadedTermStructures, const bool cacheSimData,
    const bool allowPartialScenarios, const ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig,
    const bool handlePseudoCurrencies, const ext::shared_ptr<Scenario>& offSetScenario)
    : SimMarket(handlePseudoCurrencies), parameters_(parameters), filter_(ext::make_shared<ScenarioFilter>()),
      useSpreadedTermStructures_(useSpreadedTermStructures), cacheSimData_(cacheSimData),
      allowPartialScenarios_(allowPartialScenarios), iborFallbackConfig_(iborFallbackConfig),
      offsetScenario_(offSetScenario) {

    asof_ = initMarket->asofDate();
    LOG("Building ScenarioSimMarket with as of " << io::iso_date(asof_));

    // Check SSM parameters
    validateParameters();

    // Create all of the market structures and populate the SSM quote containers.
    BuildContext bc{ initMarket, configuration, curveConfigs, todaysMarketParams, continueOnError };
    createMarketStructures(bc);

    // If specified, modify curves following the curve algebra specs.
    applyCurveAlgebra();

    // Apply the offset scenario if one is provided.
    applyOffsetScenario();

    // Build the base scenarios, baseScenario_ and baseScenarioAbsolute_.
    buildBaseScenario(initMarket);

    if (ScenarioInformation::instance().isEnabled()) {
        scenarioInformationSetter_ = ext::make_shared<QuantExt::ScenarioInformationSetter>();
        scenarioInformationSetter_->setParentScenario(baseScenarioAbsolute_);
        scenarioInformationSetter_->setChildScenario(baseScenarioAbsolute_);
    }
}

void ScenarioSimMarket::addSwapIndexToSsm(const std::string& indexName) {
    auto dsc = parameters_->swapIndices().find(indexName);
    QL_REQUIRE(dsc != parameters_->swapIndices().end(),
               "addSwapIndexToSsm: index '" << indexName << "' not found in ssm parameters.");
    DLOG("Adding swap index " << indexName << " with discounting index " << dsc->second);
    addSwapIndex(indexName, dsc->second, Market::defaultConfiguration);
}

void ScenarioSimMarket::reset() {
    auto filterBackup = filter_;
    // no filter
    filter_ = QuantLib::ext::make_shared<ScenarioFilter>();
    // reset eval date
    Settings::instance().evaluationDate() = baseScenario_->asof();
    // reset numeraire and label
    numeraire_ = baseScenario_->getNumeraire();
    label_ = baseScenario_->label();
    // delete the sim data cache
    cachedSimData_.clear();
    cachedSimDataActive_.clear();
    // reset term structures
    applyScenario(baseScenario_);
    // clear delta scenario keys
    diffToBaseKeys_.clear();
    // see the comment in update() for why this is necessary...
    if (ObservationMode::instance().mode() == ObservationMode::Mode::Unregister) {
        QuantLib::ext::shared_ptr<QuantLib::Observable> obs = QuantLib::Settings::instance().evaluationDate();
        obs->notifyObservers();
    }
    // restore the filter
    filter_ = filterBackup;
    // reset asd cache
    cachingAsd_ = true;
    firstAsdDate_ = {};
    asdCacheCounter_ = 0;
    asdCache_ = {};
}

void ScenarioSimMarket::applyScenario(const QuantLib::ext::shared_ptr<QuantExt::Scenario>& s) {

    auto scenario = s;
    if (useSpreadedTermStructures_ && scenario->isAbsolute())
        scenario = absoluteToSpreadedScenario(s, baseScenarioAbsolute_, parameters_);

    currentScenario_ = scenario;

    if (ScenarioInformation::instance().isEnabled()) {
        QuantLib::ext::shared_ptr<QuantExt::Scenario> currentScenarioAbsolute = currentScenario_;
        if (!currentScenario_->isAbsolute())
            currentScenarioAbsolute =
                addDifferenceToScenario(baseScenarioAbsolute_, currentScenario_, baseScenarioAbsolute_->asof());
        scenarioInformationSetter_->setParentScenario(baseScenarioAbsolute_);
        scenarioInformationSetter_->setChildScenario(currentScenarioAbsolute);
    }

    if (auto deltaScenario = QuantLib::ext::dynamic_pointer_cast<DeltaScenario>(scenario)) {

        // 1 handle delta scenario

        /* our assumption is that either all or none of the scenarios we apply are
           delta scenarios or the base scenario */

        if (deltaScenario != nullptr) {
            for (auto const& key : diffToBaseKeys_) {
                auto it = simData_.find(key);
                if (it != simData_.end()) {
                    it->second->setValue(baseScenario_->get(key));
                }
            }
            diffToBaseKeys_.clear();
            auto delta = deltaScenario->delta();
            bool missingPoint = false;
            for (auto const& key : delta->keys()) {
                auto it = simData_.find(key);
                if (it == simData_.end()) {
                    ALOG("simulation data point missing for key " << key);
                    missingPoint = true;
                } else {
                    if (filter_->allow(key)) {
                        it->second->setValue(delta->get(key));
                        diffToBaseKeys_.insert(key);
                    }
                }
            }
            QL_REQUIRE(!missingPoint, "simulation data points missing from scenario, exit.");
        }

    } else if (auto s = QuantLib::ext::dynamic_pointer_cast<SimpleScenario>(scenario); s && cacheSimData_) {

        // 2 handle cached sim data with simple scenario

        /*  apply scenario based on cached indices for simData_ for a SimpleScenario
            the scenario's keysHash() is used to make sure consistent keys are used
            if keysHash() is zero, this check is not effective (for backwards compatibility) */

        // fill cache

        if (cachedSimData_.empty() || s->keysHash() != cachedSimDataKeysHash_) {
            cachedSimData_.clear();
            cachedSimDataKeysHash_ = s->keysHash();
            Size count = 0;
            for (auto const& key : s->keys()) {
                auto it = simData_.find(key);
                if (it == simData_.end()) {
                    WLOG("simulation data point missing for key " << key);
                    cachedSimData_.push_back(QuantLib::ext::shared_ptr<SimpleQuote>());
                    cachedSimDataActive_.push_back(false);
                } else {
                    ++count;
                    cachedSimData_.push_back(it->second);
                    cachedSimDataActive_.push_back(filter_->allow(key));
                }
            }
            if (count != simData_.size() && !allowPartialScenarios_) {
                ALOG("mismatch between scenario and sim data size, " << count << " vs " << simData_.size());
                for (auto it : simData_) {
                    if (!scenario->has(it.first))
                        WLOG("Key " << it.first << " missing in scenario");
                }
                QL_FAIL("mismatch between scenario and sim data size, exit.");
            }
        }

        // apply scenario data according to cached indices

        Size i = 0;
        for (auto const& q : s->data()) {
            if (cachedSimDataActive_[i])
                cachedSimData_[i]->setValue(q);
            ++i;
        }

    } else {

        // 3 all other cases

        const vector<RiskFactorKey>& keys = scenario->keys();

        Size count = 0;
        for (const auto& key : keys) {
            // Loop through the scenario keys and check which keys are present in simData_,
            // adding to the count when a match is identified
            // Then check that the count=simData_.size - this ensures that simData_ is a valid
            // subset of the scenario - fails is a member of simData is not present in the
            // scenario
            auto it = simData_.find(key);
            if (it == simData_.end()) {
                WLOG("simulation data point missing for key " << key);
            } else {
                if (filter_->allow(key)) {
                    it->second->setValue(scenario->get(key));
                }
                count++;
            }
        }

        if (count != simData_.size() && !allowPartialScenarios_) {
            ALOG("mismatch between scenario and sim data size, " << count << " vs " << simData_.size());
            for (auto it : simData_) {
                if (!scenario->has(it.first))
                    ALOG("Key " << it.first << " missing in scenario");
            }
            QL_FAIL("mismatch between scenario and sim data size, exit.");
        }
    }

    // set numeraire, label and update date from scenario

    numeraire_ = scenario->getNumeraire();
    label_ = scenario->label();
}

void ScenarioSimMarket::preUpdate() {
    ObservationMode::Mode om = ObservationMode::instance().mode();
    if (om == ObservationMode::Mode::Disable)
        ObservableSettings::instance().disableUpdates(false);
    else if (om == ObservationMode::Mode::Defer)
        ObservableSettings::instance().disableUpdates(true);
}

void ScenarioSimMarket::updateDate(const Date& d) {
    if(d == Null<Date>())
        return;
    ObservationMode::Mode om = ObservationMode::instance().mode();
    if (d != Settings::instance().evaluationDate())
        Settings::instance().evaluationDate() = d;
    else if (om == ObservationMode::Mode::Unregister) {
        // Due to some of the notification chains having been unregistered,
        // it is possible that some lazy objects might be missed in the case
        // that the evaluation date has not been updated. Therefore, we
        // manually kick off an observer notification from this level.
        // We have unit regression tests in OREAnalyticsTestSuite to ensure
        // the various ObservationMode settings return the anticipated results.
        QuantLib::ext::shared_ptr<QuantLib::Observable> obs = QuantLib::Settings::instance().evaluationDate();
        obs->notifyObservers();
    }
}

Date ScenarioSimMarket::loadNextScenario(const Date& d) {
    QL_REQUIRE(scenarioGenerator_ != nullptr, "ScenarioSimMarket::update: no scenario generator set");
    loadedScenario_ = scenarioGenerator_->next(d);
    return loadedScenario_->asof();
}

void ScenarioSimMarket::applyLoadedScenario() {
    applyScenario(loadedScenario_);
}

void ScenarioSimMarket::postUpdate() {
    ObservationMode::Mode om = ObservationMode::instance().mode();
    // Observation Mode - key to update these before fixings are set
    if (om == ObservationMode::Mode::Disable) {
        refresh();
        ObservableSettings::instance().enableUpdates();
    } else if (om == ObservationMode::Mode::Defer) {
        ObservableSettings::instance().enableUpdates();
    }
}

void ScenarioSimMarket::setAsd(Size cacheCounter) {
    for (Size i = 0; i < asdCache_.indices.size(); ++i) {
        asd_->set(asdCache_.indexRawData[cacheCounter][i],
                  asdCache_.indices[i]->fixing(asdCache_.indexFixingDates[cacheCounter][i]));
    }

    for (Size i = 0; i < asdCache_.fxSpots.size(); ++i) {
        asd_->set(asdCache_.fxSpotRawData[cacheCounter][i], asdCache_.fxSpots[i]->value());
    }

    for (Size i = 0; i < asdCache_.creditStateKeys.size(); ++i) {
        asd_->set(asdCache_.creditStateRawData[cacheCounter][i], currentScenario_->get(asdCache_.creditStateKeys[i]));
    }

    for (Size i = 0; i < asdCache_.survWeightKeys.size(); ++i) {
        asd_->set(asdCache_.survWeightRawData[cacheCounter][i], currentScenario_->get(asdCache_.survWeightKeys[i]));
        asd_->set(asdCache_.rrRawData[cacheCounter][i], currentScenario_->get(asdCache_.rrKeys[i]));
    }

    asd_->set(numeraire_, AggregationScenarioDataType::Numeraire);
}

void ScenarioSimMarket::updateAsd() {

    if (asd_) {

        Date d = Settings::instance().evaluationDate();

        if (cachingAsd_) {

            if (d == firstAsdDate_) {

                cachingAsd_ = false;

            } else {

                // caching on first path

                if (firstAsdDate_ == Date())
                    firstAsdDate_ = d;

                // indices

                if (asdCache_.indices.empty()) {
                    for (auto i : parameters_->additionalScenarioDataIndices()) {
                        QuantLib::ext::shared_ptr<QuantLib::Index> index;
                        try {
                            index = *iborIndex(i);
                        } catch (...) {
                        }
                        try {
                            index = *swapIndex(i);
                        } catch (...) {
                        }
                        QL_REQUIRE(index != nullptr,
                                   "ScenarioSimMarket::update() index " << i << " not found in sim market");
                        if (auto fb = QuantLib::ext::dynamic_pointer_cast<FallbackIborIndex>(index)) {
                            // proxy fallback ibor index by its rfr index's fixing
                            index = fb->rfrIndex();
                        }
                        asdCache_.indices.push_back(index);
                    }
                }

                asdCache_.indexRawData.push_back({});
                asdCache_.indexFixingDates.push_back({});
                for (Size i = 0; i<  parameters_->additionalScenarioDataIndices().size();++i) {
                    asdCache_.indexRawData.back().push_back(asd_->rawData(
                        AggregationScenarioDataType::IndexFixing, parameters_->additionalScenarioDataIndices()[i]));
                    asdCache_.indexFixingDates.back().push_back(asdCache_.indices[i]->fixingCalendar().adjust(d));
                }

                // fx spots

                if (asdCache_.fxSpots.empty()) {
                    for (auto c : parameters_->additionalScenarioDataCcys()) {
                        if (c != parameters_->baseCcy()) {
                            asdCache_.fxSpots.push_back(fxSpot(c + parameters_->baseCcy()));
                        }
                    }
                }

                asdCache_.fxSpotRawData.push_back({});
                for (auto c : parameters_->additionalScenarioDataCcys()) {
                    if (c != parameters_->baseCcy()) {
                        asdCache_.fxSpotRawData.back().push_back(asd_->rawData(AggregationScenarioDataType::FXSpot, c));
                    }
                }

                // credit states

                if (asdCache_.creditStateKeys.empty()) {
                    for (Size i = 0; i < parameters_->additionalScenarioDataNumberOfCreditStates(); ++i) {
                        RiskFactorKey key(RiskFactorKey::KeyType::CreditState, std::to_string(i));
                        QL_REQUIRE(currentScenario_->has(key), "scenario does not have key " << key);
                        asdCache_.creditStateKeys.push_back(key);
                    }
                }

                asdCache_.creditStateRawData.push_back({});
                for (Size i = 0; i < parameters_->additionalScenarioDataNumberOfCreditStates(); ++i) {
                    asdCache_.creditStateRawData.back().push_back(
                        asd_->rawData(AggregationScenarioDataType::CreditState, std::to_string(i)));
                }

                // surv weights and rrs

                if (asdCache_.survWeightKeys.empty()) {
                    for (const auto& n : parameters_->additionalScenarioDataSurvivalWeights()) {
                        RiskFactorKey key(RiskFactorKey::KeyType::SurvivalWeight, n);
                        RiskFactorKey rrKey(RiskFactorKey::KeyType::RecoveryRate, n);
                        QL_REQUIRE(currentScenario_->has(key), "scenario does not have key " << key);
                        QL_REQUIRE(currentScenario_->has(rrKey), "scenario does not have key " << key);
                        asdCache_.survWeightKeys.push_back(key);
                        asdCache_.rrKeys.push_back(rrKey);
                    }
                }

                asdCache_.survWeightRawData.push_back({});
                asdCache_.rrRawData.push_back({});
                for (const auto& n : parameters_->additionalScenarioDataSurvivalWeights()) {
                    asdCache_.survWeightRawData.back().push_back(
                        asd_->rawData(AggregationScenarioDataType::SurvivalWeight, n));
                    asdCache_.rrRawData.back().push_back(asd_->rawData(AggregationScenarioDataType::RecoveryRate, n));
                }

                setAsd(asdCache_.indexRawData.size() - 1);
            }
        }

        if (!cachingAsd_) {

            // cachingAsd_ is false

            if (d == firstAsdDate_) {
                asdCacheCounter_ = 0;
            } else {
                ++asdCacheCounter_;
            }

            setAsd(asdCacheCounter_);
        }

        asd_->next();
    }
}

bool ScenarioSimMarket::isSimulated(const RiskFactorKey::KeyType& factor) const {
    return std::find(nonSimulatedFactors_.begin(), nonSimulatedFactors_.end(), factor) == nonSimulatedFactors_.end();
}

Handle<YieldTermStructure> ScenarioSimMarket::getYieldCurve(const string& yieldSpecId,
                                                            const TodaysMarketParameters& todaysMarketParams,
                                                            const string& configuration,
                                                            const QuantLib::ext::shared_ptr<Market>& market) const {

    // If yield spec ID is "", return empty Handle
    if (yieldSpecId.empty())
        return Handle<YieldTermStructure>();

    if (todaysMarketParams.hasConfiguration(configuration)) {
        // Look for yield spec ID in index curves of todays market
        if (todaysMarketParams.hasMarketObject(MarketObject::IndexCurve)) {
            for (const auto& indexMapping : todaysMarketParams.mapping(MarketObject::IndexCurve, configuration)) {
                if (indexMapping.second == yieldSpecId) {
                    if (market) {
                        return market->iborIndex(indexMapping.first, configuration)->forwardingTermStructure();
                    } else {
                        return iborIndex(indexMapping.first, configuration)->forwardingTermStructure();
                    }
                }
            }
        }

        // Look for yield spec ID in yield curves of todays market
        if (todaysMarketParams.hasMarketObject(MarketObject::YieldCurve)) {
            for (const auto& yieldMapping : todaysMarketParams.mapping(MarketObject::YieldCurve, configuration)) {
                if (yieldMapping.second == yieldSpecId) {
                    if (market) {
                        return market->yieldCurve(yieldMapping.first, configuration);
                    } else {
                        return yieldCurve(yieldMapping.first, configuration);
                    }
                }
            }
        }

        // Look for yield spec ID in discount curves of todays market
        if (todaysMarketParams.hasMarketObject(MarketObject::DiscountCurve)) {
            for (const auto& discountMapping : todaysMarketParams.mapping(MarketObject::DiscountCurve, configuration)) {
                if (discountMapping.second == yieldSpecId) {
                    if (market) {
                        return market->discountCurve(discountMapping.first, configuration);
                    } else {
                        return discountCurve(discountMapping.first, configuration);
                    }
                }
            }
        }
    } else if (configuration != Market::defaultConfiguration) {
        // try to fall back on default configuration
        return getYieldCurve(yieldSpecId, todaysMarketParams, Market::defaultConfiguration);
    }

    // If yield spec ID still has not been found, return empty Handle
    return Handle<YieldTermStructure>();
}

Handle<YieldTermStructure> ScenarioSimMarket::getYieldCurve(const std::string& key) const {
    RiskFactorKey rf = parseRiskFactorKey(key + "/0");
    switch (rf.keytype) {
    case RiskFactorKey::KeyType::DiscountCurve:
        return this->discountCurve(rf.name);
    case RiskFactorKey::KeyType::YieldCurve:
        return this->yieldCurve(rf.name);
    case RiskFactorKey::KeyType::IndexCurve:
        return this->iborIndex(rf.name)->forwardingTermStructure();
    default:
        QL_FAIL("ScenarioSimMarket::getYieldCurve(" << key << "): key type " << rf.keytype
                                                    << " not suitable for yield curves. Internal error. Contact dev.");
    }
}

void ScenarioSimMarket::applyCurveAlgebra() {
    LOG("Applying " << parameters_->curveAlgebraData().data().size() << " curve algebra rules...");
    for (auto const& a : parameters_->curveAlgebraData().data()) {
        DLOG("Processing curve algebra rule for key " << a.key());
        QL_REQUIRE(a.operationType() == "Spreaded",
                   "ScenarioSimMarket::applyCurveAlgebra(): operation type must be 'Spreaded'.");
        auto rfKeyTarget = parseRiskFactorKey(a.key() + "/0");
        switch (rfKeyTarget.keytype) {
        case RiskFactorKey::KeyType::DiscountCurve:
        case RiskFactorKey::KeyType::YieldCurve:
        case RiskFactorKey::KeyType::IndexCurve:
            applyCurveAlgebraSpreadedYieldCurve(a);
            break;
        case RiskFactorKey::KeyType::CommodityCurve:
            applyCurveAlgebraCommodityPriceCurve(a);
            break;
        case RiskFactorKey::KeyType::IntradayPowerCurve:
            applyCurveAlgebraIntradayPowerPriceCurve(a);
            break;
        default:
            QL_FAIL("ScenarioSimMarket::applyCurveAlgebra(): target key type "
                    << rfKeyTarget.keytype
                    << " not supported for curve algebra. Expected: DiscountCurve, YieldCurve, IndexCurve or CommodityCurve. ");
        }
    }
}

void ScenarioSimMarket::applyCurveAlgebraSpreadedYieldCurve(
    const ScenarioSimMarketParameters::CurveAlgebraData::Curve& a) {
    std::vector<Handle<YieldTermStructure>> bases;
    std::vector<double> multiplier;
    for (auto const& arg : a.arguments()) {
        auto v = parseListOfValues(arg);
        bases.push_back(getYieldCurve(v[0]));
        multiplier.push_back(v.size() <= 1 ? 1.0 : parseReal(v[1]));
        DLOG("curve " << a.key() << " is set as spreaded over " << v[0] << ", multiplier " << multiplier.back());
    }
    auto target = getYieldCurve(a.key());
    if (auto c = QuantLib::ext::dynamic_pointer_cast<InterpolatedDiscountCurve2>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else if (auto c = QuantLib::ext::dynamic_pointer_cast<SpreadedDiscountCurve>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else {
        QL_FAIL("ScenarioSimMarket::applyCurveAlgebraSpreadedRateCurve(): target curve could not be cast to one of the "
                "supported curve types. Internal error, contact dev.");
    }
}

void makeCommodityPriceCurveSpreaded(const Handle<PriceTermStructure>& target,
                                     const std::vector<Handle<PriceTermStructure>>& bases,
                                     const std::vector<double>& multiplier) {
    if (auto c = QuantLib::ext::dynamic_pointer_cast<InterpolatedPriceCurve<Linear>>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else if (auto c = QuantLib::ext::dynamic_pointer_cast<SpreadedPriceTermStructure>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else if (auto c = QuantLib::ext::dynamic_pointer_cast<CommodityBasisPriceCurveWrapper>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else if (auto c = QuantLib::ext::dynamic_pointer_cast<InterpolatedPriceCurve<BackwardFlat>>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else if (auto c = QuantLib::ext::dynamic_pointer_cast<InterpolatedPriceCurve<LogLinear>>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else if (auto c = QuantLib::ext::dynamic_pointer_cast<InterpolatedPriceCurve<Cubic>>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else if (auto c = QuantLib::ext::dynamic_pointer_cast<InterpolatedPriceCurve<LinearFlat>>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else if (auto c = QuantLib::ext::dynamic_pointer_cast<InterpolatedPriceCurve<LogLinearFlat>>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else if (auto c = QuantLib::ext::dynamic_pointer_cast<InterpolatedPriceCurve<CubicFlat>>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else if (auto c = QuantLib::ext::dynamic_pointer_cast<InterpolatedPriceCurve<ForwardFlat>>(*target)) {
        c->makeThisCurveSpreaded(bases, multiplier);
    } else {
        QL_FAIL("makeCommodityPriceCurveSpreaded(): target curve could not be cast to one of the "
                "supported curve types. Internal error, contact dev.");
    }
}

void ScenarioSimMarket::applyCurveAlgebraCommodityPriceCurve(
    const ScenarioSimMarketParameters::CurveAlgebraData::Curve& a) {
    std::vector<Handle<PriceTermStructure>> bases;
    std::vector<double> multiplier;
    for (auto const& arg : a.arguments()) {
        auto v = parseListOfValues(arg);
        auto rf = parseRiskFactorKey(v[0] + "/0");
        bases.push_back(commodityIndex(rf.name)->priceCurve());
        multiplier.push_back(v.size() <= 1 ? 1.0 : parseReal(v[1]));
        DLOG("curve " << a.key() << " is set as spreaded over " << v[0] << ", multiplier " << multiplier.back());
    }
    auto rf = parseRiskFactorKey(a.key() + "/0");
    auto target = commodityIndex(rf.name)->priceCurve();
    makeCommodityPriceCurveSpreaded(target, bases, multiplier);
}

void ScenarioSimMarket::applyCurveAlgebraIntradayPowerPriceCurve(const ScenarioSimMarketParameters::CurveAlgebraData::Curve& a) {
    std::vector<Handle<PriceTermStructure>> bases;
    std::vector<double> multiplier;
    for (auto const& arg : a.arguments()) {
        auto v = parseListOfValues(arg);
        auto rf = parseRiskFactorKey(v[0] + "/0");
        QL_REQUIRE(rf.keytype == RiskFactorKey::KeyType::CommodityCurve,
                   "ScenarioSimMarket::applyCurveAlgebraIntradayPowerPriceCurve(): argument curve "
                       << v[0] << " is not of type CommodityCurve. Internal error, contact dev.");
        bases.push_back(commodityIndex(rf.name)->priceCurve());
        multiplier.push_back(v.size() <= 1 ? 1.0 : parseReal(v[1]));
        DLOG("curve " << a.key() << " is set as spreaded over " << v[0] << ", multiplier " << multiplier.back());
    }
    auto rf = parseRiskFactorKey(a.key() + "/0");
    QL_REQUIRE(rf.keytype == RiskFactorKey::KeyType::IntradayPowerCurve,
               "ScenarioSimMarket::applyCurveAlgebraIntradayPowerPriceCurve(): target curve "
                   << a.key() << " is not of type IntradayPowerCurve. Internal error, contact dev.");
    auto target = intradayPowerIndex(rf.name)->priceCurve();
    auto& avgDayPriceCurve = target->averageDayPriceCurve();
    makeCommodityPriceCurveSpreaded(avgDayPriceCurve, bases, multiplier);
}

void ScenarioSimMarket::createMarketStructures(const BuildContext& bc) {

    bool gotException = false;
    for (const auto& param : parameters_->parameters()) {
        try {
            boost::timer::cpu_timer timer;

            // Name the parameters for readability in the case statements below.
            const RiskFactorKey::KeyType rfKeyType = param.first;
            const bool simulate = param.second.first;
            const set<string>& names = param.second.second;

            // A lambda used below to make the switch statement cleaner and avoid repetition.
            auto buildForNames = [rfKeyType, &gotException](const auto& names, auto&& build) {
                for (const auto& name : names) {
                    bool simDataWritten = false;
                    try {
                        build(name, simDataWritten);
                    } catch (const std::exception& e) {
                        processException(e, name, rfKeyType, simDataWritten);
                        gotException = true;
                    }
                }
            };

            // Build the risk factors for each risk factor type.
            switch (rfKeyType) {

            case RiskFactorKey::KeyType::FXSpot: {
                map<string, Handle<Quote>> fxQuotes;
                buildForNames(names, [&](const auto& name, bool& written) {
                    createFxSpot(rfKeyType, name, simulate, written, bc, fxQuotes);
                });
                fx_ = ext::make_shared<FXTriangulation>(fxQuotes);
                break;
            }

            case RiskFactorKey::KeyType::DiscountCurve:
            case RiskFactorKey::KeyType::YieldCurve:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createYieldCurve(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::IndexCurve: {
                // Make sure we build overnight indices first, so that we can build dependent ibor fallback indices.
                vector<string> orderedIndexNames = dependentRfrIndicesFirst(names, asof_, iborFallbackConfig_);
                buildForNames(orderedIndexNames, [&](const auto& name, bool& written) {
                    createIndexCurve(rfKeyType, name, simulate, written, bc);
                });
                break;
            }

            case RiskFactorKey::KeyType::EquitySpot:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createEquitySpot(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::DividendYield:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createYieldCurve(rfKeyType, name, simulate, written, bc);
                    // Equity spots and index and yield curves have been added to SSM. Now can create equity index.
                    createEquityIndex(name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::SecuritySpread:
                for (const auto& name : names) {
                    // The types under SecuritySpread are optional and only emit a debug log if not added.
                    try {
                        createSecuritySpread(rfKeyType, name, simulate, bc);
                    } catch (const std::exception& e) {
                        DLOG("ScenarioSimMarket: adding security spread for " << name << " failed: " << e.what());
                    }

                    try {
                        // Whether to simulate is determined by the default curves section in the parameters.
                        // Do we want to specify the simulation of security recovery rates separately?
                        bool simulateSecurityRr = parameters_->simulateRecoveryRates();
                        auto rfKeyType = RiskFactorKey::KeyType::RecoveryRate;
                        bool simDataWrittenUnused = false;
                        createRecoveryRate(rfKeyType, name, simulateSecurityRr, simDataWrittenUnused, bc);
                    } catch (const std::exception& e) {
                        DLOG("ScenarioSimMarket: adding security recovery for " << name << " failed: " << e.what());
                    }

                    try {
                        createSecurityConversionFactor(name, bc);
                    } catch (const std::exception& e) {
                        DLOG("ScenarioSimMarket: adding conversion factor for " << name << " failed: " << e.what());
                    }

                    try {
                        createSecurityPrice(name, bc);
                    } catch (const std::exception& e) {
                        DLOG("ScenarioSimMarket: adding security price for " << name << " failed: " << e.what());
                    }
                }
                break;

            case RiskFactorKey::KeyType::YieldVolatility:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createYieldVol(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::SwaptionVolatility:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createSwaptionVol(rfKeyType, name, simulate, written, bc, gotException);
                });
                break;

            case RiskFactorKey::KeyType::OptionletVolatility:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createOptionletVol(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::SurvivalProbability:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createSurvivalProbability(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::RecoveryRate:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createRecoveryRate(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::CDSVolatility:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createCdsVol(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::FXVolatility:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createFxVol(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::EquityVolatility:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createEquityVol(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::BaseCorrelation:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createBaseCorrelation(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::CPIIndex:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createCpiIndex(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::ZeroInflationCurve:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createZeroInflationCurve(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::ZeroInflationCapFloorVolatility:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createZeroInflationCapFloorVol(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::YoYInflationCurve:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createYoyInflationCurve(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::YoYInflationCapFloorVolatility:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createYoyInflationCapFloorVol(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::CommodityCurve: {
                // Some commodity curves depend on others e.g. basis curves depend on other commodity curves.
                // Make sure we build them in the correct order.
                vector<string> curveNames = orderCommodityCurves(names, bc.initMarket, bc.configuration);
                buildForNames(curveNames, [&](const auto& name, bool& written) {
                    createCommodityCurve(rfKeyType, name, simulate, written, bc);
                });
                break;
            }

            case RiskFactorKey::KeyType::CommodityVolatility:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createCommodityVol(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::BondFutureVolatility:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createBondFutureVol(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::Correlation:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createCorrelation(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::CPR:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createCpr(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::IntradayPowerCurve:
                buildForNames(names, [&](const auto& name, bool& written) {
                    createIntradayPowerCurve(rfKeyType, name, simulate, written, bc);
                });
                break;

            case RiskFactorKey::KeyType::SurvivalWeight:
                // nothing to do, these are written to asd
                break;

            case RiskFactorKey::KeyType::CreditState:
                // nothing to do, these are written to asd
                break;

            case RiskFactorKey::KeyType::Theta:
                // nothing to do, used only for sensi analysis
                break;

            case RiskFactorKey::KeyType::None:
                WLOG("ScenarioSimMarket: encountered risk factor key 'None'");
                break;
            }

            // Log the number of risk factors built for this type and the time taken.
            if (!names.empty()) {
                DLOG("built " << std::left << std::setw(25) << rfKeyType << std::right << std::setw(10)
                    << names.size() << std::setprecision(3) << std::setw(15)
                    << static_cast<double>(timer.elapsed().wall) / 1E6 << " ms");
            }

        } catch (const std::exception& e) {
            string errMsg = "ScenarioSimMarket: top level catch - this should never happen, contact dev. "
                "Results are likely wrong or incomplete.";
            StructuredMessage(StructuredMessage::Category::Error, StructuredMessage::Group::Curve,
                e.what(), {{"exceptionType", errMsg}}).log();
            processException(e);
            gotException = true;
        }
    }

    // swap indices
    DLOG("ScenarioSimMarket: building swap indices");
    for (const auto& it : parameters_->swapIndices()) {
        try {
            addSwapIndexToSsm(it.first);
        } catch (const std::exception& e) {
            processException(e);
            gotException = true;
        }
    }

    QL_REQUIRE(bc.continueOnError || !gotException, "Got at least one exception during SSM build. Aborting since "
        "continueOnError is false. Check structured messages for details.");
}

void ScenarioSimMarket::createFxSpot(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc, map<string, Handle<Quote>>& outFxQuotes) {

    DLOG("ScenarioSimMarket: start adding FX spot for " << name);

    // Get the initial base FX quote value.
    Real v = bc.initMarket->fxSpot(name, bc.configuration)->value();
    auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 1.0 : v);
    Handle<Quote> qh(q);

    // Add to FX quotes map.
    if (useSpreadedTermStructures_)
        outFxQuotes.try_emplace(name, makeDerivedQuotePtr(qh, [v](Real x) { return x * v; }));
    else
        outFxQuotes.try_emplace(name, qh);

    // Add to SSM simulation data if simulated.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;
    if (simulate) {
        RiskFactorKey riskFactorKey(rfKeyType, name);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, v);
    }
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, {});
    simDataWritten = true;

    DLOG("ScenarioSimMarket: finished adding FX spot for " << name);
}

void ScenarioSimMarket::createYieldCurve(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding yield curve for " << name);

    auto yct = riskFactorYieldCurve(rfKeyType);
    Handle<YieldTermStructure> initYts = yct == YieldCurveType::Discount ?
        bc.initMarket->discountCurve(name, bc.configuration) : bc.initMarket->yieldCurve(yct, name, bc.configuration);
    const vector<Period>& tenors = yct == YieldCurveType::EquityDividend ?
        parameters_->equityDividendTenors(name) : parameters_->yieldCurveTenors(name);
    Handle<YieldTermStructure> ych = createYts(name, rfKeyType, simulate, simDataWritten, initYts, TARGET(), tenors);
    yieldCurves_.try_emplace(std::tuple{ Market::defaultConfiguration, yct, name }, ych);

    DLOG("ScenarioSimMarket: finished adding yield curve for " << name);
}

void ScenarioSimMarket::createIndexCurve(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding index curve for " << name);

    // Get the index handle.
    vector<string> indexTokens;
    split(indexTokens, name, boost::is_any_of("-"));
    Handle<IborIndex> index;
    if (indexTokens[1] == "GENERIC") {
        // If we have a generic curve build the index using the index currency's discount curve.
        index = Handle<IborIndex>(parseIborIndex(name, bc.initMarket->discountCurve(indexTokens[0], bc.configuration)));
    } else {
        index = bc.initMarket->iborIndex(name, bc.configuration);
    }
    QL_REQUIRE(!index.empty(), "ScenarioSimMarket: Ibor index handle for " << name << " is empty");

    // Create the new SSM yield term structure handle.
    Handle<YieldTermStructure> initIndexYts = index->forwardingTermStructure();
    const vector<Period>& tenors = parameters_->yieldCurveTenors(name);
    Handle<YieldTermStructure> ych = createYts(name, rfKeyType, simulate, simDataWritten, initIndexYts,
        index->fixingCalendar(), tenors);

    // Get the original index if `index` is a fallback index.
    if (auto fallbackIndex = ext::dynamic_pointer_cast<FallbackOvernightIndex>(*index))
        index = Handle<IborIndex>(fallbackIndex->originalIndex());
    else if (auto fallbackIndex = ext::dynamic_pointer_cast<FallbackIborIndex>(*index))
        index = Handle<IborIndex>(fallbackIndex->originalIndex());

    // Clone the index linked to the new SSM yield term structure handle as forwarding term structure.
    ext::shared_ptr<IborIndex> ssmIndex = index->clone(ych);

    // Handle Ibor fallback indices.
    if (iborFallbackConfig_ && iborFallbackConfig_->isIndexReplaced(name, asof_)) {

        const auto& fallbackData = iborFallbackConfig_->fallbackData(name);
        auto ssmRfrIndexIt = iborIndices_.find(std::pair{Market::defaultConfiguration, fallbackData.rfrIndex});
        QL_REQUIRE(ssmRfrIndexIt != iborIndices_.end(), "Could not build ibor fallback index '" << name
            << "', because rfr index '" << fallbackData.rfrIndex << "' is not present in scenario sim market. "
            "Check if the rfr index is in the scenario sim market parameters.");

        auto ssmRfrIndex = ext::dynamic_pointer_cast<OvernightIndex>(*ssmRfrIndexIt->second);
        QL_REQUIRE(ssmRfrIndex, "Could not cast '" << fallbackData.rfrIndex << "' to overnight index when "
            "building the ibor fallback index '" << name << "'");

        bool useRfr = iborFallbackConfig_->useRfrCurveInSimulationMarket();
        if (auto onIndex = ext::dynamic_pointer_cast<OvernightIndex>(ssmIndex))
            ssmIndex = ext::make_shared<QuantExt::FallbackOvernightIndex>(onIndex, ssmRfrIndex, fallbackData.spread,
                fallbackData.switchDate, useRfr);
        else
            ssmIndex = ext::make_shared<QuantExt::FallbackIborIndex>(ssmIndex, ssmRfrIndex, fallbackData.spread,
                fallbackData.switchDate, useRfr);

        DLOG("ScenarioSimMarket: built ibor fall back index '" << name << "' with rfr index '" << fallbackData.rfrIndex
            << "', spread " << fallbackData.spread << " and use rfr curve in SSM " << std::boolalpha << useRfr);
    }

    // Add the new SSM index to the market's ibor indices map.
    iborIndices_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmIndex);

    DLOG("ScenarioSimMarket: finished adding index curve for " << name);
}

void ScenarioSimMarket::createEquitySpot(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding equity spot for " << name);

    // Get the initial base equity spot quote value.
    Real v = bc.initMarket->equitySpot(name, bc.configuration)->value();
    auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 1.0 : v);
    Handle<Quote> qh(q);

    // Add to market's equity spots map.
    auto eqSpotKey = std::pair{Market::defaultConfiguration, name};
    if (useSpreadedTermStructures_)
        equitySpots_.try_emplace(eqSpotKey, makeDerivedQuotePtr(qh, [v](Real x) { return x * v; }));
    else
        equitySpots_.try_emplace(eqSpotKey, qh);

    // Add to SSM simulation data if simulated.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;
    if (simulate) {
        RiskFactorKey riskFactorKey(rfKeyType, name);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, v);
    }
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, {});
    simDataWritten = true;

    DLOG("ScenarioSimMarket: finished adding equity spot for " << name);
}

void ScenarioSimMarket::createEquityIndex(const string& name, bool simulate, bool& simDataWritten,
    const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding equity index for " << name);

    // First get Forecast Curve
    string forecastCurve;
    if (bc.curveConfigs.hasEquityCurveConfig(name)) {
        // From the equity config, get the currency and forecast curve of the equity
        auto eqConfig = bc.curveConfigs.equityCurveConfig(name);
        string forecastName = eqConfig->forecastingCurve();
        string eqCcy = eqConfig->currency();
        // Build a YieldCurveSpec and extract the yieldCurveSpec name
        YieldCurveSpec ycspec(eqCcy, forecastName);
        forecastCurve = ycspec.name();
        TLOG("Got forecast curve '" << forecastCurve << "' from equity curve config for " << name);
    }

    // Get the forecast term structure from this SSM.
    Handle<YieldTermStructure> forecastTs = getYieldCurve(forecastCurve,
        bc.todaysMarketParams, Market::defaultConfiguration);
    Handle<EquityIndex2> eqIndex = bc.initMarket->equityCurve(name, bc.configuration);

    // If forecast term structure is empty, fall back on this SSM's discount curve.
    if (forecastTs.empty()) {
        string ccy = eqIndex->currency().code();
        TLOG("Falling back on discount curve for currency '" << ccy << "' for equity forecast curve '" << name << "'");
        forecastTs = discountCurve(ccy);
    }

    // Handle to equity spot quote and dividend yield term structure from this SSM.
    auto eqSpot = equitySpot(name, bc.configuration);
    auto divYts = yieldCurve(YieldCurveType::EquityDividend, name, bc.configuration);

    // Store the new SSM equity index in the market's equity indices map.
    auto ssmEqIndex = eqIndex->clone(eqSpot, forecastTs, divYts, eqIndex->announcedDividendCurve());
    equityCurves_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmEqIndex);

    DLOG("ScenarioSimMarket: finished adding equity index for " << name);
}

void ScenarioSimMarket::createSecuritySpread(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding security spread for " << name);

    // Get the initial base security spread quote value.
    Real v = bc.initMarket->securitySpread(name, bc.configuration)->value();
    auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : v);
    Handle<Quote> qh(q);

    // Add to market's security spreads map.
    auto secSpreadKey = std::pair{ Market::defaultConfiguration, name };
    if (useSpreadedTermStructures_)
        securitySpreads_.try_emplace(secSpreadKey, makeDerivedQuotePtr(qh, [v](Real x) { return x + v; }));
    else
        securitySpreads_.try_emplace(secSpreadKey, qh);

    // Add to SSM simulation data if simulated.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;
    if (simulate) {
        RiskFactorKey riskFactorKey(rfKeyType, name);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, v);
    }
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, {});

    DLOG("ScenarioSimMarket: finished adding security spread for " << name);
}

void ScenarioSimMarket::createRecoveryRate(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding recovery rate for " << name);

    // Get the initial base recovery rate quote value.
    Real v = bc.initMarket->recoveryRate(name, bc.configuration)->value();
    auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 1.0 : v);
    Handle<Quote> qh(q);

    // Add to market's recovery rates map.
    auto rrKey = std::pair{ Market::defaultConfiguration, name };
    if (useSpreadedTermStructures_)
        recoveryRates_.try_emplace(rrKey, makeDerivedQuotePtr(qh, [v](Real x) { return x * v; }));
    else
        recoveryRates_.try_emplace(rrKey, qh);

    // Add to SSM simulation data if simulated.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;
    if (simulate) {
        RiskFactorKey riskFactorKey(rfKeyType, name);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, v);
    }
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, {});
    simDataWritten = true;

    DLOG("ScenarioSimMarket: finished adding recovery rate for " << name);
}

void ScenarioSimMarket::createSecurityConversionFactor(const string& name, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding security conversion factor for " << name);

    // Get the initial base conversion factor quote value.
    Real v = bc.initMarket->conversionFactor(name, bc.configuration)->value();
    Handle<Quote> qh(ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 1.0 : v));

    // Add to market's conversion factors map.
    auto cfKey = std::pair{ Market::defaultConfiguration, name };
    if (useSpreadedTermStructures_)
        conversionFactors_.try_emplace(cfKey, makeDerivedQuotePtr(qh, [v](Real x) { return x * v; }));
    else
        conversionFactors_.try_emplace(cfKey, qh);

    // Add the future price here also if it has not been added.
    StructuredSecurityId ssid{ name };
    string futureContract = ssid.futureContract();
    auto futurePriceKey = std::pair{ Market::defaultConfiguration, futureContract };
    if (!securityPrices_.contains(futurePriceKey)) {
        Real futurePx = bc.initMarket->securityPrice(futureContract, bc.configuration)->value();
        Handle<Quote> futureQh(ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 1.0 : futurePx));
        if (useSpreadedTermStructures_)
            securityPrices_.try_emplace(futurePriceKey, makeDerivedQuotePtr(futureQh,
                [futurePx](Real x) { return x * futurePx; }));
        else
            securityPrices_.try_emplace(futurePriceKey, futureQh);

        DLOG("ScenarioSimMarket: added future price for " << futureContract);
    }

    DLOG("ScenarioSimMarket: finished adding security conversion factor for " << name);
}

void ScenarioSimMarket::createSecurityPrice(const string& name, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding security price for " << name);

    // Get the initial security price quote value.
    Real v = bc.initMarket->securityPrice(name, bc.configuration)->value();
    Handle<Quote> qh(ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 1.0 : v));

    // Add to market's security prices map.
    auto spKey = std::pair{ Market::defaultConfiguration, name };
    if (useSpreadedTermStructures_)
        securityPrices_.try_emplace(spKey, makeDerivedQuotePtr(qh, [v](Real x) { return x * v; }));
    else
        securityPrices_.try_emplace(spKey, qh);

    DLOG("ScenarioSimMarket: finished adding security price for " << name);
}

void ScenarioSimMarket::createSwaptionVol(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc, bool& gotException) {

    // Parse this early to perform the validation.
    const string& smileDynamics = parameters_->swapVolSmileDynamics(name);
    auto stickyness = parseStickyness(smileDynamics);
    QL_REQUIRE(stickyness == Stickyness::StickyStrike || stickyness == Stickyness::StickyMoneyness
        || stickyness == Stickyness::StickySABR, "ScenarioSimMarket: smile dynamics should be StickyStrike, "
        "StickyMoneyness or StickySABR for " << name << " but got " << smileDynamics);

    // Get the initial market's swaption volatility structure.
    // If stickyness is StickySABR, we care about whether the initial market swaption volatility structure is a proxy 
    // volatility structure. In this case, we store a handle to the underlying structure in `initSvsh` and a keep a 
    // pointer to the initial market proxy in `initProxy`.
    const auto& initSvs = *bc.initMarket->swaptionVol(name, bc.configuration);
    RelinkableHandle<SwaptionVolatilityStructure> initSvsh(initSvs);
    ext::shared_ptr<ProxySwaptionVolatility> initProxy;
    if (stickyness == Stickyness::StickySABR) {
        initProxy = ext::dynamic_pointer_cast<ProxySwaptionVolatility>(initSvs);
        if (initProxy) {
            DLOG("ScenarioSimMarket: detected ProxySwaptionVolatility for " << name << " and stickyness is StickySABR");
            initSvsh.linkTo(*initProxy->baseVol());
        }
    }

    // Variables used below.
    const string& shortSwapIndexBase = bc.initMarket->shortSwapIndexBase(name, bc.configuration);
    const string& swapIndexBase = bc.initMarket->swapIndexBase(name, bc.configuration);
    const string& decayMode = parameters_->swapVolDecayMode();
    bool cubeConfigured = parameters_->swapVolIsCube(name);

    // Is the initial market swaption volatility structure an ATM matrix or a single constant value.
    bool initIsAtmOrConstant = ext::dynamic_pointer_cast<SwaptionVolatilityMatrix>(*initSvsh) != nullptr ||
        ext::dynamic_pointer_cast<ConstantSwaptionVolatility>(*initSvsh) != nullptr;

    // Deal with case of non-simulated swaption volatility and return early.
    if (!simulate) {
        auto ssmSvs = createNonSimYieldSwaptionVol(name, initSvsh, decayMode, cubeConfigured, initIsAtmOrConstant);
        pair swaptionKey{ Market::defaultConfiguration, name };
        swaptionCurves_.try_emplace(swaptionKey, ssmSvs);
        swaptionIndexBases_.try_emplace(swaptionKey, pair{ shortSwapIndexBase, swapIndexBase });
        swaptionIndexBases_.try_emplace(swaptionKey, pair{ swapIndexBase, swapIndexBase });
        return;
    }

    // Deal with case of simulated swaption volatility.

    // Gather configured parameters.
    const vector<Period>& optionTenors = parameters_->swapVolExpiries(name);
    const vector<Period>& underlyingTenors = parameters_->swapVolTerms(name);
    const vector<Real>& strikeSpreads = parameters_->swapVolStrikeSpreads(name);
    bool simulateAtmOnly = parameters_->simulateSwapVolATMOnly();

    // Perform initial validation.
    QL_REQUIRE(!optionTenors.empty(), "ScenarioSimMarket: got no option tenors for " << name);
    QL_REQUIRE(!underlyingTenors.empty(), "ScenarioSimMarket: got no underlying tenors for " << name);
    if (simulateAtmOnly) {
        QL_REQUIRE(strikeSpreads.size() == 1, "ScenarioSimMarket: simulateAtmOnly is true for " << name
            << " so expected 1 strike spread but got " << strikeSpreads.size());
        QL_REQUIRE(close_enough(strikeSpreads[0], 0), "ScenarioSimMarket: simulateAtmOnly is true for " << name
            << " so expected single strike spread of 0 but got " << strikeSpreads[0]);
    } else {
        QL_REQUIRE(!strikeSpreads.empty(), "ScenarioSimMarket: got no strike spreads for " << name);
    }

    // We should have a strike spread of 0 in the list of strike spreads representing the ATM slice. Store it's index.
    Size atmStrikeSpreadIdx = 0;
    if (!simulateAtmOnly) {
        auto it = std::find_if(strikeSpreads.begin(), strikeSpreads.end(), [](Real s) { return close_enough(s, 0.0); });
        QL_REQUIRE(it != strikeSpreads.end(), "ScenarioSimMarket: expected strike spreads for " << name
            << " to contain an element equal to 0 representing the ATM slice");
        atmStrikeSpreadIdx = std::distance(strikeSpreads.begin(), it);
    }

    // Get swaption volatility cube if relevant.
    ext::shared_ptr<QuantLib::SwaptionVolatilityCube> initCube;
    if ((cubeConfigured && !initIsAtmOrConstant) || stickyness == Stickyness::StickySABR) {
        auto tmp = ext::dynamic_pointer_cast<SwaptionVolCubeWithATM>(*initSvsh);
        QL_REQUIRE(tmp, "ScenarioSimMarket: expected a SwaptionVolCubeWithATM initial market structure for " << name);
        initCube = tmp->cube();
    }

    // Swaption volatility build context for the methods below.
    SwaptionVolBuildContext ctx{ gotException, initSvsh, initCube, initProxy, swapIndexBase, shortSwapIndexBase,
        optionTenors, underlyingTenors, strikeSpreads, cubeConfigured, atmStrikeSpreadIdx, simulateAtmOnly,
        initIsAtmOrConstant, decayMode, stickyness };

    // Create the SSM structures.
    ext::shared_ptr<SwaptionVolatilityStructure> ssmSvs;
    if (stickyness == Stickyness::StickySABR) {
        ssmSvs = createSwaptionVolSabr(rfKeyType, name, simDataWritten, bc, ctx);
    } else {
        ssmSvs = createSwaptionVol(rfKeyType, name, simDataWritten, bc, ctx);
    }

    // Set attributes and add to market's swaptionCurves_ and indices container.
    ssmSvs->setAdjustReferenceDate(false);
    ssmSvs->enableExtrapolation();
    pair swaptionKey{ Market::defaultConfiguration, name };
    swaptionCurves_.try_emplace(swaptionKey, ssmSvs);
    swaptionIndexBases_.try_emplace(swaptionKey, pair{ shortSwapIndexBase, swapIndexBase });
    swaptionIndexBases_.try_emplace(swaptionKey, pair{ swapIndexBase, swapIndexBase });
}

void ScenarioSimMarket::createYieldVol(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    // Parse this early to perform the validation. The yield volatility structure that is created is an ATM structure.
    // Also swap index base and short swap index base are not provided for yield volatilities so they can't be set up 
    // with absolute moneyness in the current set-up even if we had strike spreads and strike dependent volatilities.
    const string& smileDynamics = parameters_->yieldVolSmileDynamics(name);
    auto stickyness = parseStickyness(smileDynamics);
    QL_REQUIRE(stickyness == Stickyness::StickyStrike, "ScenarioSimMarket: smile dynamics can only be StickyStrike"
        " for " << name << " but got " << smileDynamics);

    // Get the initial market's yield volatility structure.
    auto initSvsh = bc.initMarket->yieldVol(name, bc.configuration);

    // Variables used below.
    const string& decayMode = parameters_->yieldVolDecayMode();

    // Is the initial market swaption volatility structure an ATM matrix or a single constant value.
    bool initIsAtmOrConstant = ext::dynamic_pointer_cast<SwaptionVolatilityMatrix>(*initSvsh) != nullptr ||
        ext::dynamic_pointer_cast<ConstantSwaptionVolatility>(*initSvsh) != nullptr;

    // Deal with case of non-simulated yield volatility and return early.
    if (!simulate) {
        bool cubeConfigured = false;
        auto ssmSvs = createNonSimYieldSwaptionVol(name, initSvsh, decayMode, cubeConfigured, initIsAtmOrConstant);
        yieldVolCurves_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmSvs);
        return;
    }

    // Deal with case of simulated yield volatility. Currently ATM only.

    // Configured option tenors and underlying tenors.
    const vector<Period>& optionTenors = parameters_->yieldVolExpiries();
    const vector<Period>& underlyingTenors = parameters_->yieldVolTerms();
    Size nOptionTenors = optionTenors.size();
    Size nUnderlyingTenors = underlyingTenors.size();

    // Containers to store the ATM yield volatility quote and value for each option and underlying tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // To store the ATM yield volatility quotes. Populate below and used later to create the SSM vol structures.
    QuoteVec quotes;
    quotes.reserve(nOptionTenors * nUnderlyingTenors);

    // Indexing function for the matrix of ATM quotes where i is option tenor index and j is underlying tenor index.
    auto idxFn = [nUnderlyingTenors](Size i, Size j) {
        return i * nUnderlyingTenors + j;
    };

    // Store the shifts if the yield volatilities are shifted lognormal.
    vector<vector<Real>> shifts(nOptionTenors, vector<Real>(nUnderlyingTenors, 0.0));

    // For ATM vol querying, set the strike to Null<Real>()
    Real strike = Null<Real>();

    // Option tenor times and underlying swap lengths needed for coordinates.
    vector<Time> optionTimes;
    optionTimes.reserve(nOptionTenors);
    vector<Real> underlyingLengths;
    underlyingLengths.reserve(nUnderlyingTenors);

    // Populate the option times, underlying lengths, quotes and the SSM simulation data containers.
    for (Size i = 0; i < nOptionTenors; ++i) {
        optionTimes.push_back(initSvsh->timeFromReference(initSvsh->optionDateFromTenor(optionTenors[i])));
        for (Size j = 0; j < nUnderlyingTenors; ++j) {
            if (i == 0)
                underlyingLengths.push_back(initSvsh->swapLength(underlyingTenors[j]));

            if (initSvsh->volatilityType() == ShiftedLognormal)
                shifts[i][j] = initSvsh->shift(optionTenors[i], underlyingTenors[j]);

            Real vol = initSvsh->volatility(optionTenors[i], underlyingTenors[j], strike, true);
            auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
            quotes.emplace_back(q);

            Size idx = idxFn(i, j);
            RiskFactorKey riskFactorKey(rfKeyType, name, idx);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, vol);
        }
    }

    // Write the simulation data for the yield volatility ATM surface to the SSM containers.
    vector<Real> strikeSpreads{0.0};
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { optionTimes, underlyingLengths, strikeSpreads });
    simDataWritten = true;

    // Create the yield volatility ATM surface.
    bool stickyAbsMoneyness = false;
    ext::shared_ptr<SwaptionVolatilityStructure> ssmSvs;
    if (useSpreadedTermStructures_) {
        // Need to reshape the quote handles for the constructor below.
        QuoteMatrix quotesReshaped;
        quotesReshaped.reserve(quotes.size());
        for (const auto& q : quotes)
            quotesReshaped.push_back({ q });

        auto decay = parseDecayMode(decayMode);
        auto ycrd = parseYieldCurveRollDown(parameters_->yieldCurveRollDown());
        ssmSvs = ext::make_shared<SpreadedSwaptionVolatility>(initSvsh, optionTenors, underlyingTenors, strikeSpreads,
            quotesReshaped, nullptr, nullptr, nullptr, nullptr, stickyAbsMoneyness, decay, ycrd);
    } else {
        // Need to reshape the quotes for the constructor below.
        QuoteMatrix quotesReshaped(nOptionTenors, QuoteVec(nUnderlyingTenors));
        for (Size i = 0; i < nOptionTenors; ++i) {
            for (Size j = 0; j < nUnderlyingTenors; ++j) {
                quotesReshaped[i][j] = quotes[idxFn(i, j)];
            }
        }

        // Firstly, set `ssmSvs` equal to the ATM structure.
        bool flatExtrapolation = true;
        ssmSvs = ext::make_shared<SwaptionVolatilityMatrix>(initSvsh->calendar(),
            initSvsh->businessDayConvention(), optionTenors, underlyingTenors, quotesReshaped, initSvsh->dayCounter(),
            flatExtrapolation, initSvsh->volatilityType(), shifts);
        ssmSvs->enableExtrapolation();

        // If the initial market structure is not ATM or constant, i.e. cube, wrap the SSM ATM above.
        if (!initIsAtmOrConstant) {
            // floating reference date matrix in sim market. If we have a cube, we keep the vol spreads constant under 
            // scenarios. Notice that the cube is from todaysmarket, so it has a fixed reference date, which means that 
            // we keep the smiles constant in terms of vol spreads when moving forward in time. Notice also that the 
            // volatility will be "sticky strike", i.e. it will not react to changes in the ATM level.
            Handle<SwaptionVolatilityStructure> ssmAtmSvsh(ssmSvs);
            ssmSvs = ext::make_shared<SwaptionVolatilityConstantSpread>(ssmAtmSvsh, initSvsh);
        }
    }

    // Set attributes and add it to the market's yieldVolCurves_ container.
    ssmSvs->setAdjustReferenceDate(false);
    ssmSvs->enableExtrapolation();
    yieldVolCurves_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmSvs);
}

void ScenarioSimMarket::createOptionletVol(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding cap floor volatiliity for " << name);

    // Be clear about what optionlet volatility smile dynamics are supported.
    const string& smileDynamics = parameters_->capFloorVolSmileDynamics(name);
    auto stickyness = parseStickyness(smileDynamics);
    QL_REQUIRE(stickyness == Stickyness::StickyStrike || stickyness == Stickyness::StickyMoneyness
        || stickyness == Stickyness::StickySABR, "ScenarioSimMarket: smile dynamics should be StickyStrike, "
        "StickyMoneyness or StickySABR for " << name << " but got " << smileDynamics);

    // Get the initial base market optionlet volatility structure.
    auto initOvsh = bc.initMarket->capFloorVol(name, bc.configuration);

    // Get IR index name and rate tenor.
    auto indexNameRateCompPeriod = bc.initMarket->capFloorVolIndexBase(name, bc.configuration);
    const auto& [indexName, rateCompPeriod] = indexNameRateCompPeriod;
    ext::shared_ptr<IborIndex> index;
    if (!indexName.empty())
        index = parseIborIndex(indexName);

    // Deal with case of non-simulated optionlet volatility and return early.
    if (!simulate) {
        ReactionToTimeDecay decayMode = parseDecayMode(parameters_->capFloorVolDecayMode());
        auto ssmOvs = ext::make_shared<DynamicOptionletVolatilityStructure>(*initOvsh, 0, NullCalendar(), decayMode);
        ssmOvs->setAdjustReferenceDate(false);
        ssmOvs->enableExtrapolation();
        capFloorCurves_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmOvs);
        capFloorIndexBase_.try_emplace(std::pair{ Market::defaultConfiguration, name }, indexNameRateCompPeriod);
        return;
    }

    // Deal with case of simulated optionlet volatility.

    // Delegate to helper methods depending on what we are looking for.
    Handle<OptionletVolatilityStructure> ssmOvsh;
    if (stickyness == Stickyness::StickySABR) {

        // Sticky SABR needs to know if the initial market volatility structure is a SABR or a proxy to a SABR.
        const auto& initOvs = *initOvsh;
        RelinkableHandle<OptionletVolatilityStructure> baseOvs;
        auto proxy = ext::dynamic_pointer_cast<ProxyOptionletVolatility>(initOvs);
        if (proxy)
            baseOvs.linkTo(*proxy->baseVol());
        else
            baseOvs.linkTo(initOvs);

        ssmOvsh = createOptionletVolSabr(rfKeyType, name, simDataWritten, bc, index, baseOvs, rateCompPeriod, proxy);

    } else {
        ssmOvsh = createOptionletVolStrikes(rfKeyType, name, simDataWritten, bc, index, initOvsh,
            rateCompPeriod, stickyness);
    }

    // Final steps common to all.
    ssmOvsh->setAdjustReferenceDate(false);
    ssmOvsh->enableExtrapolation();
    capFloorCurves_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmOvsh);
    capFloorIndexBase_.try_emplace(std::pair{ Market::defaultConfiguration, name }, indexNameRateCompPeriod);

    DLOG("ScenarioSimMarket: finished adding cap floor volatiliity for " << name);
}

void ScenarioSimMarket::createSurvivalProbability(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding survival probability for " << name);

    // Check the SSM configured tenors for the default curve.
    const vector<Period>& tenors = parameters_->defaultTenors(name);
    QL_REQUIRE(!tenors.empty(), "ScenarioSimMarket: default curve tenors are empty for " << name);
    QL_REQUIRE(tenors.front() > 0 * Days, "ScenarioSimMarket: default curve tenors must not include t=0 for " << name);

    // Get the initial base market credit curve, its default probability term structure and day counter.
    auto initCreditCurve = bc.initMarket->defaultCurve(name, bc.configuration);
    const auto& initDpts = initCreditCurve->curve();
    DayCounter dc = initDpts->dayCounter();

    // Curve times and dates for the SSM survival curve. The first element is always t=0 and asof_.
    vector<Date> dates(1, asof_);
    dates.reserve(1 + tenors.size());
    vector<Real> times(1, 0.0);
    times.reserve(1 + tenors.size());
    for (const auto& tenor : tenors) {
        dates.push_back(asof_ + tenor);
        times.push_back(dc.yearFraction(asof_, dates.back()));
    }

    // To hold the survival probability quotes for the SSM survival curve.
    QuoteVec quotes;
    quotes.reserve(dates.size());

    // The first element is always 1.0 for t = 0.
    quotes.emplace_back(ext::make_shared<SimpleQuote>(1.0));

    // Containers to store the simulation data, i.e., survival probability quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Populate quotes. Also, populate the simulation data containers if the risk factor is simulated.
    for (Size i = 0; i < dates.size() - 1; ++i) {
        Probability sp = initDpts->survivalProbability(dates[i + 1]);
        DLOG("ScenarioSimMarket default curve " << name << " survival[" << i << "]=" << sp);
        auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 1.0 : sp);
        quotes.emplace_back(q);
        if (simulate) {
            RiskFactorKey riskFactorKey(rfKeyType, name, i);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, sp);
        }
    }

    // Write the simulation data for the survival probability curve to the global containers.
    vector<Real> dpSsmTimes(std::next(times.begin()), times.end());
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { dpSsmTimes });
    simDataWritten = true;

    // Create the SSM default probability term structure.
    Handle<DefaultProbabilityTermStructure> ssmDpts;
    const string& extrapolation = parameters_->defaultCurveExtrapolation();
    if (useSpreadedTermStructures_) {
        using Curve = QuantExt::SpreadedSurvivalProbabilityTermStructure;
        auto ycrd = parseYieldCurveRollDown(parameters_->yieldCurveRollDown());
        ssmDpts = Handle<DefaultProbabilityTermStructure>(ext::make_shared<Curve>(initDpts, times, quotes,
            ::parseExtrapolation<Curve>(extrapolation), ycrd));
    } else {
        using Curve = QuantExt::SurvivalProbabilityCurve<LogLinear>;
        Calendar cal = parseCalendar(parameters_->defaultCurveCalendar(name));
        ssmDpts = Handle<DefaultProbabilityTermStructure>(ext::make_shared<Curve>(dates, quotes, dc, cal,
            QuoteVec{}, vector<Date>{}, LogLinear(), ::parseExtrapolation<Curve>(extrapolation)));
    }
    ssmDpts->setAdjustReferenceDate(false);
    ssmDpts->enableExtrapolation();

    // Create the wrapping CreditCurve and store it in the market's defaultCurves_ container.
    auto ssmCreditCurve = ext::make_shared<CreditCurve>(ssmDpts, initCreditCurve->rateCurve(),
        initCreditCurve->recovery(), initCreditCurve->refData());
    defaultCurves_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmCreditCurve);

    DLOG("ScenarioSimMarket: finished adding survival probability for " << name);
}

void ScenarioSimMarket::createCdsVol(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding CDS volatility for " << name);

    // Be clear about what CDS volatility smile dynamics are supported.
    const string& smileDynamics = parameters_->cdsVolSmileDynamics(name);
    auto stickyness = parseStickyness(smileDynamics);
    QL_REQUIRE(stickyness == Stickyness::StickyStrike || stickyness == Stickyness::StickyMoneyness,
        "ScenarioSimMarket: smile dynamics should be StickyStrike or StickyMoneyness for " << name
        << " but got " << smileDynamics);

    // Get the initial base market credit volatility curve.
    Handle<QuantExt::CreditVolCurve> initCvch = bc.initMarket->cdsVol(name, bc.configuration);

    // We use this hardcoded CDS term a few places below.
    Real cdsTermYrs = 5.0;

    // Deal with case of non-simulated credit volatility and return early.
    if (!simulate) {
        const string& decayModeStr = parameters_->cdsVolDecayMode();
        DLOG("Deterministic CDS Vols with decay mode " << decayModeStr << " for " << name);
        ReactionToTimeDecay decayMode = parseDecayMode(decayModeStr);

        // TODO: support strike and term dependence, hardcoded term 5y.
        Handle<BlackVolTermStructure> baseBvtsh(ext::make_shared<BlackVolFromCreditVolWrapper>(initCvch, cdsTermYrs));
        Handle<BlackVolTermStructure> bvtsh(ext::make_shared<QuantExt::DynamicBlackVolTermStructure<tag::curve>>(
            baseBvtsh, 0, NullCalendar(), decayMode, stickyness));
        Handle<CreditVolCurve> ssmCvch(ext::make_shared<CreditVolCurveWrapper>(bvtsh));

        // Add to the market's cdsVols_ and return early.
        ssmCvch->setAdjustReferenceDate(false);
        if (initCvch->allowsExtrapolation())
            ssmCvch->enableExtrapolation();
        cdsVols_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmCvch);

        return;
    }

    // Deal with the case of simulated credit volatility.

    // Containers to store the simulation data, i.e., CDS volatility quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Store the quotes for the SSM credit volatility curve i.e. ATM vols or vol spreads for each configured tenor.
    QuoteVec quotes;
    vector<Date> expiryDates;
    vector<Time> expiryTimes;
    const vector<Period>& expiryTenors = parameters_->cdsVolExpiries();
    DayCounter dc = initCvch->dayCounter();
    quotes.reserve(expiryTenors.size());
    expiryDates.reserve(expiryTenors.size());
    expiryTimes.reserve(expiryTenors.size());

    for (Size i = 0; i < expiryTenors.size(); ++i) {
        Date expiryDate = asof_ + expiryTenors[i];
        expiryDates.push_back(expiryDate);
        expiryTimes.push_back(dc.yearFraction(asof_, expiryDate));
        Volatility vol = initCvch->volatility(expiryDate, cdsTermYrs, Null<Real>(), initCvch->type());
        auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
        quotes.emplace_back(q);
        RiskFactorKey riskFactorKey(rfKeyType, name, i);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, vol);
    }

    // Write the simulation data for the CDS volatility curve to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { expiryTimes });
    simDataWritten = true;

    // Create the SSM credit volatility structure.
    Handle<QuantExt::CreditVolCurve> ssmCvch;
    if (useSpreadedTermStructures_ || parameters_->simulateCdsVolATMOnly()) {

        // Create the quotes for the SpreadedCreditVolCurve that we use below.
        QuoteVec spreads = quotes;
        if (parameters_->simulateCdsVolATMOnly()) {
            for (Size i = 0; i < quotes.size(); i++) {
                spreads[i] = Handle<Quote>(makeDerivedQuotePtr(quotes[i],
                    [atmVol = quotes[i]->value()](Real x) { return x - atmVol; }));
            }
        }

        // Want the CDS terms and their SSM credit curves, if any.
        vector<Period> simTerms;
        vector<Handle<CreditCurve>> simTermCurves;
        if (bc.curveConfigs.hasCdsVolCurveConfig(name)) {
            // Get the term curves from the curve config if possible
            auto cc = bc.curveConfigs.cdsVolCurveConfig(name);
            simTerms = cc->terms();
            for (const string& termCurveSpecName : cc->termCurves())
                simTermCurves.push_back(defaultCurve(parseCurveSpec(termCurveSpecName)->curveConfigID()));
        } else {
            // Get terms from initial market's CreditVolCurve and assume that the default curve names follow 
            // the naming convention <credit_vol_curve_name>_<term> e.g. CDXNAHYS24V1_5Y
            simTerms = initCvch->terms();
            for (const Period& simTerm : simTerms)
                simTermCurves.push_back(defaultCurve(name + "_" + to_string(simTerm)));
        }

        // Create the structure.
        bool stickyMoneyness = stickyness == Stickyness::StickyMoneyness;
        auto cdsVolDecay = parseDecayMode(parameters_->cdsVolDecayMode());
        ssmCvch = Handle<CreditVolCurve>(ext::make_shared<SpreadedCreditVolCurve>(initCvch, expiryDates, spreads,
            stickyMoneyness, simTerms, simTermCurves, cdsVolDecay));

    } else {
        // TODO: support strike and term dependence.
        Handle<BlackVolTermStructure> bvts(ext::make_shared<BlackVarianceCurve3>(0, NullCalendar(),
            initCvch->businessDayConvention(), dc, expiryTimes, quotes, false));
        ssmCvch = Handle<CreditVolCurve>(ext::make_shared<CreditVolCurveWrapper>(bvts));
    }

    // Update attributes and add to the market's cdsVols_ container.
    ssmCvch->setAdjustReferenceDate(false);
    if (initCvch->allowsExtrapolation())
        ssmCvch->enableExtrapolation();
    cdsVols_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmCvch);

    DLOG("ScenarioSimMarket: finished adding CDS volatility for " << name);
}

void ScenarioSimMarket::createFxVol(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding FX volatility for " << name);

    // Be clear about what FX volatility smile dynamics are supported.
    const string& smileDynamics = parameters_->fxVolSmileDynamics(name);
    auto stickyness = parseStickyness(smileDynamics);
    QL_REQUIRE(stickyness == Stickyness::StickyStrike || stickyness == Stickyness::StickyMoneyness,
        "ScenarioSimMarket: smile dynamics should be StickyStrike or StickyMoneyness for " << name
        << " but got " << smileDynamics);

    // Get the initial base market FX volatility structure.
    Handle<BlackVolTermStructure> initFxvh = bc.initMarket->fxVol(name, bc.configuration);

    // Need the inverse currency pair below.
    QL_REQUIRE(name.size() == 6, "ScenarioSimMarket: invalid ccy pair while adding FX volatility for " << name);
    string forCcy = name.substr(0, 3);
    string domCcy = name.substr(3, 3);
    string inverseName = domCcy + forCcy;

    // Deal with case of non-simulated FX volatility and return early.
    if (!simulate) {
        string decayModeStr = parameters_->fxVolDecayMode();
        DLOG("Deterministic FX volatilites with decay mode " << decayModeStr << " for " << name);
        ReactionToTimeDecay decayMode = parseDecayMode(decayModeStr);

        // Currently only FX volatility structures without a strike dependence are supported, so we use:
        // a) the more efficient curve tag
        // b) a hard coded sticky strike stickiness, since then no yield term structures and no fx spot are required
        //    to define the ATM level
        // Should be revisited if FX surfaces are supported when simulation is off.
        Handle<BlackVolTermStructure> ssmFxvh(ext::make_shared<QuantExt::DynamicBlackVolTermStructure<tag::curve>>(
            initFxvh, 0, NullCalendar(), decayMode, Stickyness::StickyStrike));

        // Add to the market's fxVols_.
        ssmFxvh->setAdjustReferenceDate(false);
        ssmFxvh->enableExtrapolation();
        fxVols_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmFxvh);

        // Add an inverted surface also to market's fxVols_.
        Handle<BlackVolTermStructure> ssmInvFxvh(ext::make_shared<BlackInvertedVolTermStructure>(ssmFxvh));
        ssmInvFxvh->enableExtrapolation();
        fxVols_.try_emplace(std::pair{ Market::defaultConfiguration, inverseName }, ssmInvFxvh);

        // Return early.
        return;
    }

    // Deal with the case of simulated FX volatility.

    // Try to get the foreign and domestic yield curve IDs from the FX volatility curve configuration.
    string forTsId;
    string domTsId;
    if (bc.curveConfigs.hasFxVolCurveConfig(name)) {
        auto fxVolConfig = bc.curveConfigs.fxVolCurveConfig(name);
        forTsId = fxVolConfig->fxForeignYieldCurveID();
        TLOG("Got foreign term structure '" << forTsId << "' from FX volatility curve config for " << name);
        domTsId = fxVolConfig->fxDomesticYieldCurveID();
        TLOG("Got domestic term structure '" << domTsId << "' from FX volatility curve config for " << name);
    }

    // Attempt to get the foreign and domestic yield curves from the initial market.
    auto initForTsh = getYieldCurve(forTsId, bc.todaysMarketParams, bc.configuration, bc.initMarket);
    TLOG("Foreign TS '" << forTsId << "' from t_0 market is " << (initForTsh.empty() ? "empty" : "not empty"));
    auto initDomTsh = getYieldCurve(domTsId, bc.todaysMarketParams, bc.configuration, bc.initMarket);
    TLOG("Domestic TS '" << domTsId << "' from t_0 market is " << (initDomTsh.empty() ? "empty" : "not empty"));

    // Fall back on discount curves for foreign and domestic currency from initial market.
    if (initForTsh.empty() || initDomTsh.empty()) {
        TLOG("Falling back on the discount curves for " << forCcy << " and " << domCcy << " from t_0 market");
        initForTsh = bc.initMarket->discountCurve(forCcy, bc.configuration);
        initDomTsh = bc.initMarket->discountCurve(domCcy, bc.configuration);
    }

    // Attempt to get the foreign and domestic yield curves from this scenario simulation market.
    auto ssmForTsh = getYieldCurve(forTsId, bc.todaysMarketParams, Market::defaultConfiguration);
    TLOG("Foreign TS '" << forTsId << "' from sim market is " << (ssmForTsh.empty() ? "empty" : "not empty"));
    auto ssmDomTsh = getYieldCurve(domTsId, bc.todaysMarketParams, Market::defaultConfiguration);
    TLOG("Domestic TS '" << domTsId << "' from sim market is " << (ssmDomTsh.empty() ? "empty" : "not empty"));

    // Fall back on discount curves for foreign and domestic currency from this scenario simulation market.
    if (ssmForTsh.empty() || ssmDomTsh.empty()) {
        TLOG("Falling back on the discount curves for " << forCcy << " and " << domCcy << " from sim market");
        ssmForTsh = discountCurve(forCcy);
        ssmDomTsh = discountCurve(domCcy);
    }

    // SSM FX spot quote.
    Handle<Quote> spot = fxSpot(name);

    // Configured expiries.
    const vector<Period>& expiryPeriods = parameters_->fxVolExpiries(name);
    vector<Time> expiryTimes;
    vector<Date> expiryDates;
    expiryTimes.reserve(expiryPeriods.size());
    expiryDates.reserve(expiryPeriods.size());
    for (const Period& expiryPeriod : expiryPeriods) {
        expiryDates.push_back(asof_ + expiryPeriod);
        expiryTimes.push_back(initFxvh->timeFromReference(expiryDates.back()));
    }

    // There are a number of possible FX volatility configurations:
    // 1) FX surface with strikes in terms of moneyness
    // 2) FX surface with strikes in terms of standard deviations
    // 3) FX curve with no strike dependence i.e. one vol per expiry

    // Build context, containing shared parameters, to be passed into the helper methods.
    FxVolBuildContext ctx{ initFxvh, spot, initForTsh, initDomTsh, ssmForTsh, ssmDomTsh,
        expiryTimes, expiryDates, stickyness };

    // Create the SSM FX volatility structure, one of 1), 2) or 3) above, based on the configuration.
    ext::shared_ptr<BlackVolTermStructure> ssmFxv;
    if (parameters_->fxVolIsSurface(name)) {
        if (parameters_->fxUseMoneyness(name)) {
            ssmFxv = createFxVolMoneyness(ctx, rfKeyType, name, simDataWritten);
        } else {
            // Assumed that because FX vol is a surface and that the strikes are not in terms of moneyness that they 
            // are in terms of standard deviations.
            ssmFxv = createFxVolStdDevs(ctx, rfKeyType, name, simDataWritten);
        }
    } else {
        ssmFxv = createFxVolCurve(ctx, rfKeyType, name, simDataWritten);
    }

    // Create the handle, set its attributes and add it to the market's fxVols_ container.
    Handle<BlackVolTermStructure> ssmFxvh(ssmFxv);
    ssmFxvh->setAdjustReferenceDate(false);
    ssmFxvh->enableExtrapolation();
    fxVols_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmFxvh);

    // Add an inverted surface also to market's fxVols_.
    Handle<BlackVolTermStructure> ssmInvFxvh(ext::make_shared<BlackInvertedVolTermStructure>(ssmFxvh));
    ssmInvFxvh->enableExtrapolation();
    fxVols_.try_emplace(std::pair{ Market::defaultConfiguration, inverseName }, ssmInvFxvh);

    DLOG("ScenarioSimMarket: finished adding FX volatility for " << name);
}

void ScenarioSimMarket::createEquityVol(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding equity volatility for " << name);

    // Be clear about what equity volatility smile dynamics are supported.
    const string& smileDynamics = parameters_->equityVolSmileDynamics(name);
    auto stickyness = parseStickyness(smileDynamics);
    QL_REQUIRE(stickyness == Stickyness::StickyStrike || stickyness == Stickyness::StickyMoneyness,
        "ScenarioSimMarket: smile dynamics should be StickyStrike or StickyMoneyness for " << name
        << " but got " << smileDynamics);

    // Get the initial base market equity volatility structure.
    Handle<BlackVolTermStructure> initEqvh = bc.initMarket->equityVol(name, bc.configuration);

    // Deal with case of non-simulated equity volatility and return early.
    if (!simulate) {
        string decayModeStr = parameters_->equityVolDecayMode();
        DLOG("Deterministic equity volatilites with decay mode " << decayModeStr << " for " << name);
        ReactionToTimeDecay decayMode = parseDecayMode(decayModeStr);

        // Currently only equity volatility structures without a strike dependence are supported, so we use:
        // a) the more efficient curve tag
        // b) a hard coded sticky strike stickiness, since then no yield term structures and no equity spot are required
        //    to define the ATM level
        // Should be revisited if equity surfaces are supported when simulation is off.
        Handle<BlackVolTermStructure> ssmEqvh(ext::make_shared<QuantExt::DynamicBlackVolTermStructure<tag::curve>>(
            initEqvh, 0, NullCalendar(), decayMode, Stickyness::StickyStrike));

        // Add to the market's equityVols_.
        ssmEqvh->setAdjustReferenceDate(false);
        if (initEqvh->allowsExtrapolation())
            ssmEqvh->enableExtrapolation();
        equityVols_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmEqvh);

        // Return early.
        return;
    }

    // Deal with the case of simulated equity volatility.

    // SSM and initial market equity indices.
    auto ssmEqIndexh = equityCurve(name, Market::defaultConfiguration);
    auto initEqIndexh = bc.initMarket->equityCurve(name, bc.configuration);

    // Day counter.
    DayCounter dc = initEqvh->dayCounter();

    // Calendar.
    Calendar cal;
    if (bc.curveConfigs.hasEquityVolCurveConfig(name)) {
        auto eqVolCurveConfig = bc.curveConfigs.equityVolCurveConfig(name);
        const string& calStr = eqVolCurveConfig->calendar();
        cal = calStr.empty() ? parseCalendar(eqVolCurveConfig->ccy()) : parseCalendar(calStr);
    }
    if (cal.empty() || cal == NullCalendar())
        cal = ssmEqIndexh->fixingCalendar();

    // Configured expiries.
    const vector<Period>& expiryPeriods = parameters_->equityVolExpiries(name);
    vector<Time> expiryTimes;
    vector<Date> expiryDates;
    expiryTimes.reserve(expiryPeriods.size());
    expiryDates.reserve(expiryPeriods.size());
    for (const Period& expiryPeriod : expiryPeriods) {
        expiryDates.push_back(cal.advance(asof_, expiryPeriod));
        expiryTimes.push_back(dc.yearFraction(asof_, expiryDates.back()));
    }

    // There are a number of possible equity volatility configurations:
    // 1) Equity surface with strikes in terms of moneyness
    // 2) Equity surface with strikes in terms of standard deviations
    // 3) Equity curve with no strike dependence i.e. one vol per expiry

    // Build context, containing shared parameters, to be passed into the helper methods.
    EquityVolBuildContext ctx{ initEqvh, ssmEqIndexh, initEqIndexh->equityDividendCurve(),
        initEqIndexh->equityForecastCurve(), ssmEqIndexh->equityDividendCurve(), ssmEqIndexh->equityForecastCurve(),
        expiryTimes, expiryDates, stickyness, cal, dc };

    // Create the SSM equity volatility structure, one of 1), 2) or 3) above, based on the configuration.
    ext::shared_ptr<BlackVolTermStructure> ssmEqv;
    if (parameters_->equityVolIsSurface(name)) {
        if (parameters_->equityUseMoneyness(name)) {
            ssmEqv = createEquityVolMoneyness(ctx, rfKeyType, name, simDataWritten);
        } else {
            // Assumed that because equity vol is a surface and that the strikes are not in terms of moneyness that they 
            // are in terms of standard deviations.
            ssmEqv = createEquityVolStdDevs(ctx, rfKeyType, name, simDataWritten);
        }
    } else {
        ssmEqv = createEquityVolCurve(ctx, rfKeyType, name, simDataWritten);
    }

    // Set attributes and add the volatility structure to the market's equityVols_ container.
    ssmEqv->setAdjustReferenceDate(false);
    if (initEqvh->allowsExtrapolation())
        ssmEqv->enableExtrapolation();
    equityVols_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmEqv);

    DLOG("ScenarioSimMarket: finished adding equity volatility for " << name);
}

void ScenarioSimMarket::createBaseCorrelation(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding base correlation for " << name);

    // Get the initial base market base correlation structure.
    auto initBctsh = bc.initMarket->baseCorrelation(name, bc.configuration);

    // Deal with case of non-simulated base correlation and return early. Just use initial market structure.
    if (!simulate) {
        baseCorrelations_.try_emplace(std::pair{ Market::defaultConfiguration, name }, initBctsh);
        return;
    }

    // Get base correlation surface detachment points and terms.
    // We deliberately take copies here as we may need to add an additional DP or term below if either is 1.
    vector<Real> detachmentPoints = parameters_->baseCorrelationDetachmentPoints();
    Size nDetachmentPoints = detachmentPoints.size();
    vector<Period> terms = parameters_->baseCorrelationTerms();
    Size nTerms = terms.size();

    // Containers to store simulation data, i.e., base correlation quote and value for each detachment point and term.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Store the quotes for the SSM base correlation surface i.e. each column is a base correlation curve for a term.
    QuoteMatrix quotes(nDetachmentPoints, QuoteVec(nTerms));

    // Populate quotes and the simulation data containers.
    vector<Real> termTimes;
    for (Size j = 0; j < nTerms; ++j) {
        Date termDate = asof_ + terms[j];
        termTimes.push_back(initBctsh->timeFromReference(termDate));
        for (Size i = 0; i < nDetachmentPoints; ++i) {
            Real baseCorr = initBctsh->correlation(termDate, detachmentPoints[i], true);
            auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : baseCorr);
            quotes[i][j] = Handle<Quote>(q);
            Size idx = i * nTerms + j;
            RiskFactorKey riskFactorKey(rfKeyType, name, idx);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, baseCorr);
        }
    }

    // Write the simulation data for the CDS volatility curve to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { detachmentPoints, termTimes });
    simDataWritten = true;

    // Both structures that we create below use bilinear interpolation and need at least 2 detachment points and 2
    // terms. If either is 1, we add an additional detachment point or term to the end of the list and copy the quotes
    // from the first detachment point or term.

    if (nTerms == 1) {
        // Add a 2nd term and copy the first column of quotes.
        terms.push_back(terms[0] + 1 * terms[0].units());
        for (Size i = 0; i < nDetachmentPoints; ++i)
            quotes[i].push_back(quotes[i][0]);
    }

    if (nDetachmentPoints == 1) {
        // Copy the first row of quotes.
        quotes.push_back(QuoteVec(terms.size()));
        for (Size j = 0; j < terms.size(); ++j)
            quotes[1][j] = quotes[0][j];

        // Add a 2nd detachment point.
        if (detachmentPoints[0] < 1.0 && !close_enough(detachmentPoints[0], 1.0))
            detachmentPoints.push_back(1.0);
        else
            detachmentPoints.insert(detachmentPoints.begin(), 0.01);
    }

    // Create the SSM base correlation structure.
    ext::shared_ptr<QuantExt::BaseCorrelationTermStructure> ssmBcts;
    if (useSpreadedTermStructures_) {
        ssmBcts = ext::make_shared<QuantExt::SpreadedBaseCorrelationCurve>(initBctsh, terms, detachmentPoints, quotes);
    } else {
        ssmBcts = ext::make_shared<InterpolatedBaseCorrelationTermStructure<Bilinear>>(
            initBctsh->settlementDays(), initBctsh->calendar(), initBctsh->businessDayConvention(),
            terms, detachmentPoints, quotes, initBctsh->dayCounter());
    }

    // Set attributes and add to the market's baseCorrelations_ container.
    ssmBcts->enableExtrapolation(initBctsh->allowsExtrapolation());
    ssmBcts->setAdjustReferenceDate(false);
    baseCorrelations_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmBcts);

    DLOG("ScenarioSimMarket: finished adding base correlation for " << name);
}

void ScenarioSimMarket::createCpiIndex(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding CPI index for " << name);

    // Get inflation index elements from the initial market.
    Handle<ZeroInflationIndex> zeroInflationIndex = bc.initMarket->zeroInflationIndex(name, bc.configuration);
    auto zits = zeroInflationIndex->zeroInflationTermStructure();
    int simLag = simulationLag(zits);
    Real baseCpi = zeroInflationIndex->fixing(zits->baseDate());
    auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 1.0 : baseCpi);
    Handle<Quote> qh(q);

    // Add to SSM simulation data if simulated.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;
    if (simulate) {
        RiskFactorKey riskFactorKey(rfKeyType, name);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, baseCpi);
    }
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, {});
    simDataWritten = true;

    // Store the new SSM inflation index in the market's inflation indices map.
    if (useSpreadedTermStructures_) {
        Handle<Quote> dqh(makeDerivedQuotePtr(qh, [baseCpi](Real x) { return x * baseCpi; }));
        auto infIndexObs = ext::make_shared<InflationIndexObserver>(zeroInflationIndex, dqh, simLag);
        baseCpis_.try_emplace(std::pair{ Market::defaultConfiguration, name }, infIndexObs);
    } else {
        auto infIndexObs = ext::make_shared<InflationIndexObserver>(zeroInflationIndex, qh, simLag);
        baseCpis_.try_emplace(std::pair{ Market::defaultConfiguration, name }, infIndexObs);
    }

    DLOG("ScenarioSimMarket: finished adding CPI index for " << name);
}

void ScenarioSimMarket::createZeroInflationCurve(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding zero inflation curve for " << name);

    // Get the initial base market zero inflation index and zero inflation term structure.
    auto initZiih = bc.initMarket->zeroInflationIndex(name, bc.configuration);
    auto initZitsh = initZiih->zeroInflationTermStructure();

    // Take the longest observation lag as the main lag for simulation.
    auto obsLags = bc.initMarket->zeroInflationObservationLags(name, bc.configuration);
    QL_REQUIRE(!obsLags.empty(), "ScenarioSimMarket: zero inflation index " << name
        << " has no observation lags defined");
    auto obsLag = obsLags.rbegin()->second;

    // Configured zero inflation tenors for simulation.
    const vector<Period>& tenors = parameters_->zeroInflationTenors(name);
    QL_REQUIRE(!tenors.empty(), "ScenarioSimMarket: zero inflation tenors are empty for " << name);
    QL_REQUIRE(tenors.front() > 0 * Days, "ScenarioSimMarket: zero inflation tenors for " << name
        << " should not include t = 0");

    // Create zero inflation term structure times.
    Date baseDate = initZitsh->baseDate();
    DayCounter dc = initZitsh->dayCounter();
    Frequency infFreq = initZitsh->frequency();
    vector<Time> times;
    times.reserve(tenors.size() + 1);
    times.push_back(-dc.yearFraction(inflationPeriod(baseDate, infFreq).first, asof_));
    for (const auto& tenor : tenors) {
        Date infDate = inflationPeriod(asof_ + tenor - obsLag, infFreq).first;
        times.push_back(dc.yearFraction(asof_, infDate));
    }

    // Containers to store the simulation data, i.e., zero inflation zero rate quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Container for the quotes.
    QuoteVec quotes;
    quotes.reserve(times.size());

    // Populate quotes and the simulation data containers.
    for (Size i = 1; i < times.size(); ++i) {

        Real rate = initZitsh->zeroRate(times[i]);
        auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : rate);

        // Use the t_1 zero rate for t_0 to ensure flat interpolation of rate for t \in [t_0, t_1].
        if (i == 1)
            quotes.emplace_back(q);
        quotes.emplace_back(q);

        if (simulate) {
            RiskFactorKey riskFactorKey(rfKeyType, name, i - 1);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, rate);
        }
    }

    // Write the simulation data for the zero inflation curve to the global containers.
    vector<Real> ssmTimes(std::next(times.begin()), times.end());
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { ssmTimes });
    simDataWritten = true;

    // Create the SSM zero inflation term structure.
    ext::shared_ptr<ZeroInflationTermStructure> ssmZits;
    if (useSpreadedTermStructures_) {
        ssmZits = ext::make_shared<SpreadedZeroInflationCurve>(initZitsh, times, quotes);
    } else {
        bool indexIsInterpolated = false;
        int simLag = simulationLag(initZitsh);
        vector<Period> crvTenors(1, 0 * Days);
        crvTenors.insert(crvTenors.end(), tenors.begin(), tenors.end());
        ssmZits = ext::make_shared<ZeroInflationCurveObserverMoving<Linear>>(0, initZiih->fixingCalendar(), dc,
            simLag, obsLag, infFreq, indexIsInterpolated, crvTenors, quotes, initZitsh->seasonality());
    }

    // Add to SSM zero inflation indices and lags.
    ssmZits->setAdjustReferenceDate(false);
    ssmZits->enableExtrapolation();
    Handle<ZeroInflationTermStructure> ssmZitsh(ssmZits);
    auto ssmZii = parseZeroInflationIndex(name, ssmZitsh);
    std::pair ziKey{ Market::defaultConfiguration, name };
    zeroInflationIndices_.try_emplace(ziKey, ssmZii);
    zeroInflationObservationLags_.try_emplace(ziKey, obsLags);

    DLOG("ScenarioSimMarket: finished adding zero inflation curve for " << name);
}

void ScenarioSimMarket::createZeroInflationCapFloorVol(RiskFactorKey::KeyType rfKeyType, const string& name,
    bool simulate, bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding zero inflation cap floor volatility for " << name);

    // Get the initial base market volatility structure.
    auto initCpiVol = bc.initMarket->cpiInflationCapFloorVolatilitySurface(name, bc.configuration);

    // Deal with case of non-simulated CPI volatility and return early. Just use initial market structure.
    // TODO: This is incorrect and needs to be fixed.
    if (!simulate) {
        initCpiVol->setAdjustReferenceDate(false);
        std::pair cpiVolKey{ Market::defaultConfiguration, name };
        cpiInflationCapFloorVolatilitySurfaces_.try_emplace(cpiVolKey, initCpiVol);
        return;
    }

    // Deal with the case of simulated CPI volatility.

    // Configured option tenors and option strikes.
    const vector<Period>& expiryTenors = parameters_->zeroInflationCapFloorVolExpiries(name);
    const vector<Real>& strikes = parameters_->zeroInflationCapFloorVolStrikes(name);
    Size nExpiries = expiryTenors.size();
    Size nStrikes = strikes.size();

    // Containers to store the simulation data, i.e., CPI volatility quote and value for each tenor and strike.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Matrix of empty quote handles to be populated below and used in creation of the SSM CPI volatility surface.
    QuoteMatrix quotes(nExpiries, QuoteVec(nStrikes));

    // Populate quotes and expiry dates.
    Period obsLag = initCpiVol->observationLag();
    bool allowExtrap = initCpiVol->allowsExtrapolation();
    vector<Date> expiryDates(nExpiries);
    vector<Time> expiryTimes(nExpiries);
    for (Size i = 0; i < nExpiries; ++i) {
        expiryDates[i] = initCpiVol->optionDateFromTenor(expiryTenors[i]);
        expiryTimes[i] = initCpiVol->timeFromReference(expiryDates[i]);
        for (Size j = 0; j < strikes.size(); ++j) {
            Real vol = initCpiVol->volatility(expiryTenors[i], strikes[j], obsLag, allowExtrap);
            auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
            quotes[i][j] = Handle<Quote>(q);
            Size idx = i * nStrikes + j;
            RiskFactorKey riskFactorKey(rfKeyType, name, idx);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, vol);
        }
    }

    // Write the simulation data for the zero inflation cap floor volatility to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { expiryTimes, strikes });
    simDataWritten = true;

    // For both SSM structures below, we need initial CPI vol structure to be a QuantExt::CPIVolatilitySurface.
    auto initCpiVolQle = ext::dynamic_pointer_cast<QuantExt::CPIVolatilitySurface>(*initCpiVol);
    QL_REQUIRE(initCpiVolQle, "ScenarioSimMarket: internal error, todays market should build "
        "QuantExt::CPIVolatiltiySurface instead of QuantLib::CPIVolatilitySurface for " << name);

    // Create the CPI volatility surface.
    ext::shared_ptr<QuantLib::CPIVolatilitySurface> ssmCpiVol;
    if (useSpreadedTermStructures_) {
        Handle<QuantExt::CPIVolatilitySurface> tmph(initCpiVolQle);
        ssmCpiVol = ext::make_shared<SpreadedCPIVolatilitySurface>(tmph, expiryDates, strikes, quotes);
    } else {
        auto ziIndex = bc.initMarket->zeroInflationIndex(name, bc.configuration);
        bool quotedInstsInterpolated = false;
        ssmCpiVol = ext::make_shared<InterpolatedCPIVolatilitySurface<Bilinear>>(expiryTenors, strikes, quotes,
            *ziIndex, quotedInstsInterpolated, initCpiVol->settlementDays(), initCpiVol->calendar(),
            initCpiVol->businessDayConvention(), initCpiVol->dayCounter(), obsLag, initCpiVolQle->capFloorStartDate(),
            Bilinear(), initCpiVolQle->volatilityType(), initCpiVolQle->displacement());
    }

    // Update attributes and add to the market's cpiInflationCapFloorVolatilitySurfaces_ container.
    ssmCpiVol->setAdjustReferenceDate(false);
    if (allowExtrap)
        ssmCpiVol->enableExtrapolation();
    cpiInflationCapFloorVolatilitySurfaces_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmCpiVol);

    DLOG("ScenarioSimMarket: finished adding zero inflation cap floor volatility for " << name);
}

void ScenarioSimMarket::createYoyInflationCurve(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding year-on-year inflation curve for " << name);

    // Get the initial base market yoy inflation index and yoy inflation term structure.
    auto initYoyiih = bc.initMarket->yoyInflationIndex(name, bc.configuration);
    auto initYoyitsh = initYoyiih->yoyInflationTermStructure();

    // Take the longest observation lag as the main lag for simulation.
    auto obsLags = bc.initMarket->yoyInflationObservationLags(name, bc.configuration);
    QL_REQUIRE(!obsLags.empty(), "ScenarioSimMarket: year-on-year inflation index " << name
        << " has no observation lags defined");
    auto obsLag = obsLags.rbegin()->second;

    // Configured year-on-year inflation tenors for simulation.
    const vector<Period>& tenors = parameters_->yoyInflationTenors(name);
    QL_REQUIRE(!tenors.empty(), "ScenarioSimMarket: year-on-year inflation tenors are empty for " << name);
    QL_REQUIRE(tenors.front() > 0 * Days, "ScenarioSimMarket: year-on-year inflation tenors for " << name
        << " should not include t = 0");

    // Create zero inflation term structure times.
    Date baseDate = initYoyitsh->baseDate();
    DayCounter dc = initYoyitsh->dayCounter();
    Frequency infFreq = initYoyitsh->frequency();
    vector<Time> times;
    times.reserve(tenors.size() + 1);
    times.push_back(-dc.yearFraction(inflationPeriod(baseDate, infFreq).first, asof_));
    for (const auto& tenor : tenors) {
        Date infDate = inflationPeriod(asof_ + tenor - obsLag, infFreq).first;
        times.push_back(dc.yearFraction(asof_, infDate));
    }

    // Containers to store the simulation data, i.e., zero inflation zero rate quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Container for the quotes.
    QuoteVec quotes;
    quotes.reserve(times.size());

    // Populate quotes and the simulation data containers.
    for (Size i = 1; i < times.size(); ++i) {

        Real rate = initYoyitsh->yoyRate(times[i]);
        auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : rate);

        // Use the t_1 rate for t_0 to ensure flat interpolation of rate for t \in [t_0, t_1].
        if (i == 1)
            quotes.emplace_back(q);
        quotes.emplace_back(q);

        if (simulate) {
            RiskFactorKey riskFactorKey(rfKeyType, name, i - 1);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, rate);
        }
    }

    // Write the simulation data for the year-on-year inflation curve to the SSM containers.
    vector<Real> ssmTimes(std::next(times.begin()), times.end());
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { ssmTimes });
    simDataWritten = true;

    // TODO: this is _not_ a floating term structure. It is only suitable for sensitivity runs.
    // Create the SSM year-on-year inflation term structure.
    ext::shared_ptr<YoYInflationTermStructure> ssmYoyits;
    if (useSpreadedTermStructures_) {
        ssmYoyits = ext::make_shared<SpreadedYoYInflationCurve>(initYoyitsh, times, quotes);
    } else {
        int simLag = simulationLag(initYoyitsh);
        vector<Period> crvTenors(1, 0 * Days);
        crvTenors.insert(crvTenors.end(), tenors.begin(), tenors.end());
        ssmYoyits = ext::make_shared<YoYInflationCurveObserverMoving<Linear>>(0, initYoyiih->fixingCalendar(), dc,
            simLag, obsLag, infFreq, initYoyiih->interpolated(), crvTenors, quotes, initYoyitsh->seasonality());
    }

    // Add to SSM year-on-year inflation indices.
    ssmYoyits->setAdjustReferenceDate(false);
    ssmYoyits->enableExtrapolation();
    Handle<YoYInflationTermStructure> ssmYoyitsh(ssmYoyits);
    ext::shared_ptr<YoYInflationIndex> ssmYoyii(initYoyiih->clone(ssmYoyitsh));
    yoyInflationIndices_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmYoyii);

    DLOG("ScenarioSimMarket: finished adding year-on-year inflation curve for " << name);
}

void ScenarioSimMarket::createYoyInflationCapFloorVol(RiskFactorKey::KeyType rfKeyType, const string& name,
    bool simulate, bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding year-on-year inflation cap floor volatility for " << name);

    // Get the initial base market volatility structure.
    auto initYoyvh = bc.initMarket->yoyCapFloorVol(name, bc.configuration);

    // Deal with case of non-simulated year-on-year volatility and return early.
    if (!simulate) {
        string decayModeStr = parameters_->yoyInflationCapFloorVolDecayMode();
        ReactionToTimeDecay decayMode = parseDecayMode(decayModeStr);
        auto ssmYoyv = ext::make_shared<QuantExt::DynamicYoYOptionletVolatilitySurface>(*initYoyvh, decayMode);
        ssmYoyv->setAdjustReferenceDate(false);
        if (initYoyvh->allowsExtrapolation())
            ssmYoyv->enableExtrapolation();
        yoyCapFloorVolSurfaces_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmYoyv);
        return;
    }

    // Deal with the case of simulated year-on-year volatility.

    // Configured option tenors and option strikes.
    const vector<Period>& expiryTenors = parameters_->yoyInflationCapFloorVolExpiries(name);
    const vector<Real>& strikes = parameters_->yoyInflationCapFloorVolStrikes(name);
    Size nExpiries = expiryTenors.size();
    Size nStrikes = strikes.size();

    // Containers to store the simulation data, i.e., CPI volatility quote and value for each tenor and strike.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Matrix of empty quote handles to be populated below and used in creation of the SSM CPI volatility surface.
    QuoteMatrix quotes(nExpiries, QuoteVec(nStrikes));

    // Populate quotes and expiry dates.
    Period obsLag = initYoyvh->observationLag();
    bool allowExtrap = initYoyvh->allowsExtrapolation();
    vector<Date> expiryDates(nExpiries);
    vector<Time> expiryTimes(nExpiries);
    for (Size i = 0; i < nExpiries; ++i) {
        expiryDates[i] = initYoyvh->optionDateFromTenor(expiryTenors[i]);
        expiryTimes[i] = initYoyvh->timeFromReference(expiryDates[i]);
        for (Size j = 0; j < strikes.size(); ++j) {
            Real vol = initYoyvh->volatility(expiryTenors[i], strikes[j], obsLag, allowExtrap);
            auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
            quotes[i][j] = Handle<Quote>(q);
            Size idx = i * nStrikes + j;
            RiskFactorKey riskFactorKey(rfKeyType, name, idx);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, vol);
        }
    }

    // Write the simulation data for the year-on-year inflation cap floor volatility to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { expiryTimes, strikes });
    simDataWritten = true;

    // Create the year-on-year inflation cap floor volatility surface.
    ext::shared_ptr<QuantExt::YoYOptionletVolatilitySurface> ssmYoyv;
    if (useSpreadedTermStructures_) {
        ssmYoyv = ext::make_shared<QuantExt::SpreadedYoYVolatilitySurface>(initYoyvh, expiryDates, strikes, quotes);
    } else {
        ssmYoyv = ext::make_shared<StrippedYoYInflationOptionletVol>(0, initYoyvh->calendar(),
            initYoyvh->businessDayConvention(), initYoyvh->dayCounter(), obsLag, initYoyvh->frequency(),
            initYoyvh->indexIsInterpolated(), expiryDates, strikes, quotes, initYoyvh->volatilityType(),
            initYoyvh->displacement());
    }

    // Update attributes and add to the market's yoyCapFloorVolSurfaces_ container.
    ssmYoyv->setAdjustReferenceDate(false);
    if (allowExtrap)
        ssmYoyv->enableExtrapolation();
    yoyCapFloorVolSurfaces_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmYoyv);

    DLOG("ScenarioSimMarket: finished adding year-on-year inflation cap floor volatility for " << name);
}

void ScenarioSimMarket::createCommodityCurve(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding commodity curve for " << name);

    // Get the initial base market commodity price term structure.
    auto initPts = bc.initMarket->commodityPriceCurve(name, bc.configuration);

    // Default preserves current behaviour of inheriting the T0 curve's own extrapolation
    // setting; an explicit sim market <Extrapolation> override takes precedence when given.
    bool allowExtrap = parameters_->commodityCurveExtrapolation().value_or(initPts->allowsExtrapolation());

    // Get the configured simulation tenors. Simulation tenors being empty at this point means
    // that we wish to use the pillar date points from the t_0 market PriceTermStructure.
    vector<Period> tenors = parameters_->commodityCurveTenors(name);
    if (tenors.empty()) {
        DLOG("ScenarioSimMarket: simulation tenors are empty for " << name << ", use T0 pillar dates for ssm curve.");
        tenors = simTenorsFromPriceCurve(initPts, asof_);
        // It isn't great to be updating parameters here. However, actual tenors are requested
        // downstream from parameters and they need to be populated.
        parameters_->setCommodityCurveTenors(name, tenors);
    }
    Size nTenors = tenors.size();

    // Containers to store the simulation data, i.e., commodity price quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Get prices at specified simulation times from time 0 market curve and place in quotes.
    QuoteVec quotes;
    quotes.reserve(nTenors);
    vector<Real> times;
    times.reserve(nTenors);
    for (Size i = 0; i < nTenors; i++) {
        Date d = asof_ + tenors[i];
        Real price = initPts->price(d, allowExtrap);
        times.push_back(initPts->timeFromReference(d));
        // If we simulate the factors and use spreaded ts, the quote should be zero
        ext::shared_ptr<SimpleQuote> q = ext::make_shared<SimpleQuote>(
            simulate && useSpreadedTermStructures_ ? 0.0 : price);
        quotes.emplace_back(q);

        if (simulate) {
            RiskFactorKey riskFactorKey(rfKeyType, name, i);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, price);
        }
    }

    // Write the simulation data for the commodity curve to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { times });
    simDataWritten = true;

    // Create the SSM commodity price term structure.
    DayCounter dc = initPts->dayCounter();
    const string& interp = parameters_->commodityCurveInterpolation(name);
    ext::shared_ptr<PriceTermStructure> ssmPts;
    if (simulate && useSpreadedTermStructures_) {
        vector<Real> simTimes;
        for (const auto& tenor : tenors)
            simTimes.push_back(dc.yearFraction(asof_, asof_ + tenor));
        if (simTimes.front() != 0.0) {
            simTimes.insert(simTimes.begin(), 0.0);
            quotes.insert(quotes.begin(), quotes.front());
        }
        auto rollDown = parsePriceCurveRollDown(parameters_->commodityCurveRollDown());
        const string& interp = parameters_->commodityCurveInterpolation(name);
        ssmPts = ext::make_shared<SpreadedPriceTermStructure>(initPts, simTimes, quotes, rollDown, interp);
    } else {
        ssmPts = makeInterpolatedPriceCurve(tenors, quotes, dc, initPts->currency(), interp);
    }

    // If the initial market curve is a basis curve, get pointer to it and update the SSM price curve.
    if (auto initBasisPts = ext::dynamic_pointer_cast<QuantExt::CommodityBasisPriceTermStructure>(*initPts)) {
        const auto& initBaseIndex = initBasisPts->baseIndex();
        string baseName = initBaseIndex->underlyingName();
        auto ssmBaseIndexIt = commodityIndices_.find({ Market::defaultConfiguration, baseName });
        QL_REQUIRE(ssmBaseIndexIt != commodityIndices_.end(), "ScenarioSimMarket: internal error: couldn't find "
            "underlying base curve '" << baseName << "' while building commodity basis curve '" << name << "'");
        ssmPts = ext::make_shared<CommodityBasisPriceCurveWrapper>(initBasisPts, *ssmBaseIndexIt->second, ssmPts);
    }

    // Update attributes and add to the market's commodityIndices_ container.
    ssmPts->setAdjustReferenceDate(false);
    ssmPts->enableExtrapolation(allowExtrap);
    Handle<PriceTermStructure> ssmPtsh(ssmPts);
    Handle<CommodityIndex> ssmIndex(parseCommodityIndex(name, false, ssmPtsh));
    commodityIndices_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmIndex);

    DLOG("ScenarioSimMarket: finished adding commodity curve for " << name);
}

void ScenarioSimMarket::createCommodityVol(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding commodity volatility for " << name);

    // Be clear about what commodity volatility smile dynamics are supported.
    const string& smileDynamics = parameters_->commodityVolSmileDynamics(name);
    auto stickyness = parseStickyness(smileDynamics);
    QL_REQUIRE(stickyness == Stickyness::StickyStrike || stickyness == Stickyness::StickyMoneyness,
        "ScenarioSimMarket: smile dynamics should be StickyStrike or StickyMoneyness for " << name
        << " but got " << smileDynamics);

    // Get the initial base market commodity volatility structure.
    auto initCommVolh = bc.initMarket->commodityVolatility(name, bc.configuration);

    // Deal with case of non-simulated commodity volatility and return early.
    if (!simulate) {
        string decayModeStr = parameters_->commodityVolDecayMode();
        DLOG("Deterministic commodity volatilites with decay mode " << decayModeStr << " for " << name);
        ReactionToTimeDecay decayMode = parseDecayMode(decayModeStr);

        auto ssmCommVol = ext::make_shared<QuantExt::DynamicBlackVolTermStructure<tag::curve>>(initCommVolh, 0,
            NullCalendar(), decayMode, stickyness);

        // Add to the market's commodityVols_.
        ssmCommVol->setAdjustReferenceDate(false);
        if (initCommVolh->allowsExtrapolation())
            ssmCommVol->enableExtrapolation();
        commodityVols_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmCommVol);

        // Return early.
        return;
    }

    // Deal with the case of simulated commodity volatility.

    // Check and reorganise moneyness to simplify subsequent code.
    vector<Real> moneyness = parameters_->commodityVolMoneyness(name);
    QL_REQUIRE(!moneyness.empty(), "ScenarioSimMarket: got empty commodity volatility moneyness for " << name);
    sort(moneyness.begin(), moneyness.end());
    auto mIt = unique(moneyness.begin(), moneyness.end(), [](const Real& x, const Real& y) { return close(x, y); });
    QL_REQUIRE(mIt == moneyness.end(), "ScenarioSimMarket: got duplicate commodity volatility moneyness for " << name);

    // Check and reorganise expiries to simplify subsequent code.
    vector<Period> expiries = parameters_->commodityVolExpiries(name);
    QL_REQUIRE(!expiries.empty(), "ScenarioSimMarket: got empty commodity volatility expiries for " << name);
    sort(expiries.begin(), expiries.end());
    auto eIt = unique(expiries.begin(), expiries.end());
    QL_REQUIRE(eIt == expiries.end(), "ScenarioSimMarket: got duplicate commodity volatility expiries for " << name);

    // Check if we have a calendar spread vol surface (naming convention: <name>_CALENDAR_SPREAD_<Offset>)
    ext::shared_ptr<CommodityVolatilityConfig> volConfig;
    if (bc.curveConfigs.hasCommodityVolatilityConfig(name))
        volConfig = bc.curveConfigs.commodityVolatilityConfig(name);
    bool isCalendarSpreadVolSurface = volConfig && volConfig->instrumentType() ==
        MarketDatum::InstrumentType::COMMODITY_CALENDAR_SPREAD_OPTION;

    // Get initial market and SSM's commodity price curve.
    // Exception expected if there is a commodity volatility structure but no corresponding commodity price curve.
    ext::shared_ptr<PriceTermStructure> initPts;
    ext::shared_ptr<PriceTermStructure> ssmPts;
    if (isCalendarSpreadVolSurface) {
        int cso = volConfig->calendarSpreadOffset();
        const string& futConvId = volConfig->futureConventionsId();
        initPts = getCalendarSpreadPriceCurve(bc.initMarket.get(), name, bc.configuration, cso, futConvId);
        ssmPts = getCalendarSpreadPriceCurve(this, name, bc.configuration, cso, futConvId);
    } else {
        initPts = *bc.initMarket->commodityPriceCurve(name, bc.configuration);
        ssmPts = *commodityPriceCurve(name, bc.configuration);
    }

    // Calculate up front the expiry times, dates and forward prices.
    Size nExpiries = expiries.size();
    vector<Date> expiryDates;
    expiryDates.reserve(nExpiries);
    vector<Time> expiryTimes;
    expiryTimes.reserve(nExpiries);
    vector<Real> forwards;
    forwards.reserve(nExpiries);
    DayCounter dc = initCommVolh->dayCounter();
    for (const auto& expiryTenor : expiries) {
        Date d = asof_ + expiryTenor;
        expiryDates.push_back(d);
        expiryTimes.push_back(dc.yearFraction(asof_, d));
        forwards.push_back(ssmPts->price(d));
    }

    // Build context, containing shared parameters, to be passed into the helper methods.
    CommVolBuildContext ctx{ bc.initMarket, initCommVolh, initPts, ssmPts, moneyness, expiryTimes, expiryDates,
        forwards, bc.configuration, dc };

    // Create the SSM commodity volatility structure i.e. moneyness surface or curve with no strike dependence.
    ext::shared_ptr<BlackVolTermStructure> ssmCommVol;
    bool isSurface = moneyness.size() > 1;
    if (isSurface) {
        ssmCommVol = createCommodityVolMoneyness(ctx, rfKeyType, name, simDataWritten);
    } else {
        ssmCommVol = createCommodityVolCurve(ctx, rfKeyType, name, simDataWritten);
    }

    // Update attributes and add to the market's commodityVols_ container.
    ssmCommVol->setAdjustReferenceDate(false);
    ssmCommVol->enableExtrapolation(initCommVolh->allowsExtrapolation());
    commodityVols_.try_emplace(std::pair{ Market::defaultConfiguration, name }, ssmCommVol);

    DLOG("ScenarioSimMarket: finished adding commodity volatility for " << name);
}

void ScenarioSimMarket::createBondFutureVol(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: building bond future volatility for " << name);

    // Containers used below.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // We only support an expiry x absolute strike surface here as the implementation was done for CRIF.

    // The new volatility strucuture to be populated.
    Handle<BlackVolTermStructure> newVol;

    // Get initial base volatility structure
    Handle<BlackVolTermStructure> baseVol = bc.initMarket->bondFutureVol(name, bc.configuration);

    // Be clear about what bond future volatility smile dynamics are supported.
    const string& smileDynamics = parameters_->bondFutureVolSmileDynamics(name);
    auto stickyness = parseStickyness(smileDynamics);
    QL_REQUIRE(stickyness == Stickyness::StickyStrike || stickyness == Stickyness::StickyMoneyness,
        "ScenarioSimMarket: smile dynamics should be StickyStrike or StickyMoneyness for " << name
        << " but got " << smileDynamics);
    bool stickyStrike = stickyness == Stickyness::StickyStrike;

    if (simulate) {
        DLOG("ScenarioSimMarket: simulating bond future volatilities for " << name
            << " with smile dynamics " << smileDynamics);
        vector<Real> moneyness = parameters_->bondFutureVolMoneyness(name);
        sortCheckUnique(moneyness, "Bond future volatility moneyness ", name,
            [](Real x, Real y) { return close(x, y); });
        vector<Period> expiries = parameters_->bondFutureVolExpiries(name);
        sortCheckUnique(expiries, "Bond future volatility expiries ", name);

        // Populate expiry times for the new volatility surface below.
        vector<Time> expiryTimes(expiries.size());
        vector<Date> expiryDates(expiries.size());
        DayCounter dayCounter = baseVol->dayCounter();
        for (Size j = 0; j < expiries.size(); ++j) {
            Date d = asof_ + expiries[j];
            expiryDates[j] = d;
            expiryTimes[j] = dayCounter.yearFraction(asof_, d);
        }

        // We set up spot moneyness below.
        // Note name may have a suffix like _CALL or _PUT which we need to strip to get the future contract name.
        string futureName{ futureContractName(name) };
        Handle<Quote> futureQuote = bc.initMarket->securityPrice(futureName, bc.configuration);
        Real futurePrice = futureQuote->value();

        // Populate the quotes for the new surface.
        QuoteMatrix quotes(moneyness.size(), QuoteVec(expiries.size()));
        Size index = 0;
        for (Size i = 0; i < moneyness.size(); ++i) {
            for (Size j = 0; j < expiries.size(); ++j) {
                Real strike = moneyness[i] * futurePrice;
                auto vol = baseVol->blackVol(expiryDates[j], strike);
                Real quoteValue = useSpreadedTermStructures_ ? 0.0 : vol;
                auto quote = ext::make_shared<SimpleQuote>(quoteValue);
                simDataTmp.emplace(RiskFactorKey{rfKeyType, name, index}, quote);
                if (useSpreadedTermStructures_) {
                    absoluteSimDataTmp.emplace(RiskFactorKey{rfKeyType, name, index}, vol);
                }
                quotes[i][j] = Handle<Quote>(quote);
                ++index;
            }
        }

        // Write the simulation data and update the flag.
        writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { moneyness, expiryTimes });
        simDataWritten = true;

        // Create the new volatility surface.
        bool flatExtrapMoneyness = true;
        if (useSpreadedTermStructures_) {
            Handle<YieldTermStructure> emptyYts;
            auto volPtr = QuantLib::ext::make_shared<SpreadedBlackVolatilitySurfaceMoneynessSpot>(
                Handle<BlackVolTermStructure>(baseVol), futureQuote, expiryTimes, moneyness, quotes, futureQuote,
                emptyYts, emptyYts, emptyYts, emptyYts, stickyStrike);
            newVol = Handle<BlackVolTermStructure>(volPtr);
        } else {
            auto volPtr = QuantLib::ext::make_shared<BlackVarianceSurfaceMoneynessSpot>(
                baseVol->calendar(), futureQuote, expiryTimes, moneyness, quotes, dayCounter, stickyStrike,
                flatExtrapMoneyness, BlackVolTimeExtrapolation::FlatVolatility, baseVol->volType(), baseVol->shift());
            newVol = Handle<BlackVolTermStructure>(volPtr);
        }

    } else {
        // This is a straight copy from other volatility structures. It will likely never be used for bond future 
        // volatilities but if it is needed, it will need to be reviewed.
        string decayModeString = parameters_->bondFutureVolDecayMode();
        DLOG("ScenarioSimMarket: deterministic bond future volatilities with decay mode " <<
            decayModeString << " for " << name);
        ReactionToTimeDecay decayMode = parseDecayMode(decayModeString);
        auto volPtr = QuantLib::ext::make_shared<QuantExt::DynamicBlackVolTermStructure<tag::curve>>(
            baseVol, 0, NullCalendar(), decayMode, stickyness);
        newVol = Handle<BlackVolTermStructure>(volPtr);
    }

    // Update attributes and add to the market's bondFutureVols_ container.
    newVol->setAdjustReferenceDate(false);
    newVol->enableExtrapolation(baseVol->allowsExtrapolation());
    bondFutureVols_.emplace(std::pair{Market::defaultConfiguration, name}, newVol);

    DLOG("ScenarioSimMarket: bond future volatility built for " << name);
}

void ScenarioSimMarket::createCorrelation(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding correlation for " << name);

    // Get the two elements involved in the correlation.
    vector<string> tokens = getCorrelationTokens(name);
    QL_REQUIRE(tokens.size() == 2, "ScenarioSimMarket: not a valid correlation pair: " << name);
    const string& elem_1 = tokens[0];
    const string& elem_2 = tokens[1];

    // Get the initial base market correlation structure.
    auto initCorrh = bc.initMarket->correlationCurve(elem_1, elem_2, bc.configuration);

    // Deal with case of non-simulated correlation and return early. Just use initial market structure.
    if (!simulate) {
        correlationCurves_.try_emplace(std::tuple{ Market::defaultConfiguration, elem_1, elem_2 }, *initCorrh);
        return;
    }

    // Deal with case of simulated correlation.

    // Configured strikes and expiries.
    const vector<Real>& strikes = parameters_->correlationStrikes();
    const vector<Period>& expiries = parameters_->correlationExpiries();
    Size nExpiries = expiries.size();

    // Only 1 strike currently supported i.e. single correlation value (nExpiries = 1) or a curve (nExpiries > 1).
    QL_REQUIRE(strikes.size() == 1, "ScenarioSimMarket: correlation with strike dependence not currently supported "
        "but got " << strikes.size() << " strikes for " << name);
    Real strike = strikes[0];

    // Containers used to store SSM quotes.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Quotes to be populated below and used in the SSM correlation structure creation.
    QuoteVec quotes;
    quotes.reserve(nExpiries);

    // Populate quotes and SSM data.
    DayCounter dc = initCorrh->dayCounter();
    vector<Time> times(nExpiries);
    for (Size j = 0; j < nExpiries; ++j) {
        Date expiryDate = asof_ + expiries[j];
        times[j] = dc.yearFraction(asof_, expiryDate);
        Real corr = initCorrh->correlation(expiryDate, strike);
        auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : corr);
        quotes.emplace_back(q);
        RiskFactorKey riskFactorKey(rfKeyType, name, j);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, corr);
    }

    // Write the simulation data for the correlation to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { strikes, times });
    simDataWritten = true;

    // Create the correlation structure.
    ext::shared_ptr<QuantExt::CorrelationTermStructure> ssmCorr;
    if (nExpiries == 1) {
        // Single correlation.
        if (useSpreadedTermStructures_) {
            ssmCorr = ext::make_shared<QuantExt::SpreadedCorrelationCurve>(initCorrh, times, quotes);
        } else {
            ssmCorr = ext::make_shared<FlatCorrelation>(initCorrh->settlementDays(),
                initCorrh->calendar(), quotes[0], dc);
        }
    } else {
        // Correlation curve.
        if (useSpreadedTermStructures_) {
            ssmCorr = ext::make_shared<QuantExt::SpreadedCorrelationCurve>(initCorrh, times, quotes);
        } else {
            ssmCorr = ext::make_shared<InterpolatedCorrelationCurve<Linear>>(times, quotes, dc, initCorrh->calendar());
        }
    }

    // Update attributes and add to the market's correlationCurves_ container.
    ssmCorr->enableExtrapolation(initCorrh->allowsExtrapolation());
    ssmCorr->setAdjustReferenceDate(false);
    correlationCurves_.try_emplace(std::tuple{ Market::defaultConfiguration, elem_1, elem_2 }, ssmCorr);

    DLOG("ScenarioSimMarket: finished adding correlation for " << name);
}

void ScenarioSimMarket::createCpr(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    DLOG("ScenarioSimMarket: start adding CPR for " << name);

    // Get the initial market value.
    Real initCpr = bc.initMarket->cpr(name, bc.configuration)->value();

    // Quote is the value from the initial market.
    auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : initCpr);

    // If CPR is being simulated, add it to SSM quote and absolute value containers.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;
    if (simulate) {
        RiskFactorKey riskFactorKey(rfKeyType, name);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, initCpr);
    }
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, {});
    simDataWritten = true;

    // Create the CPR quote and add it to the market's CPR container.
    if (useSpreadedTermStructures_) {
        auto qSpreaded = makeDerivedQuotePtr(Handle<Quote>(q), [initCpr](Real x) { return initCpr + x; });
        cprs_.try_emplace(std::pair{ Market::defaultConfiguration, name }, qSpreaded);
    } else {
        cprs_.try_emplace(std::pair{ Market::defaultConfiguration, name }, q);
    }

    DLOG("ScenarioSimMarket: finished adding CPR for " << name);
}

void ScenarioSimMarket::createIntradayPowerCurve(RiskFactorKey::KeyType rfKeyType, const string& name, bool simulate,
    bool& simDataWritten, const BuildContext& bc) {

    // At the moment only shifts of the day average price, the shape factors will not be shifted
    DLOG("ScenarioSimMarket: start adding intra-day power curve for " << name);

    // Get the initial base market intraday power curve and associated average price term structure.
    auto initIpch = bc.initMarket->intradayPowerPriceCurve(name, bc.configuration);
    QL_REQUIRE(!initIpch.empty(), "ScenarioSimMarket: initial intraday power curve for " << name << " is empty");
    const auto& initAvgDayPtsh = initIpch->averageDayPriceCurve();
    bool allowExtrap = initIpch->allowsExtrapolation();

    // Get the configured simulation tenors. Simulation tenors being empty at this point means
    // that we wish to use the pillar date points from the t_0 market PriceTermStructure.
    vector<Period> tenors = parameters_->intradayPowerCurveTenors(name);
    if (tenors.empty()) {
        DLOG("ScenarioSimMarket: simulation tenors are empty for " << name << ", use T0 pillar dates for ssm curve.");
        tenors = simTenorsFromPriceCurve(initAvgDayPtsh, asof_);
        // It isn't great to be updating parameters here. However, actual tenors are requested
        // downstream from parameters and they need to be populated.
        parameters_->setIntradayPowerCurveTenors(name, tenors);
    }
    Size nTenors = tenors.size();

    // Containers to store the simulation data, i.e., commodity price quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Get prices at specified simulation times from time 0 market curve and place in quotes.
    QuoteVec quotes;
    quotes.reserve(nTenors);
    vector<Real> times;
    times.reserve(nTenors);
    for (Size i = 0; i < nTenors; i++) {
        Date d = asof_ + tenors[i];
        Real price = initAvgDayPtsh->price(d, allowExtrap);
        times.push_back(initAvgDayPtsh->timeFromReference(d));
        // If we simulate the factors and use spreaded ts, the quote should be zero
        ext::shared_ptr<SimpleQuote> q = ext::make_shared<SimpleQuote>(
            simulate && useSpreadedTermStructures_ ? 0.0 : price);
        quotes.emplace_back(q);

        if (simulate) {
            RiskFactorKey riskFactorKey(rfKeyType, name, i);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, price);
        }
    }

    // Write the simulation data for the commodity curve to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { times });
    simDataWritten = true;

    // Create the SSM average price term structure.
    DayCounter dc = initAvgDayPtsh->dayCounter();
    const string& interp = parameters_->intradayPowerCurveInterpolation(name);
    ext::shared_ptr<PriceTermStructure> ssmAvgDayPts;
    if (simulate && useSpreadedTermStructures_) {
        vector<Real> simTimes;
        for (const auto& tenor : tenors)
            simTimes.push_back(dc.yearFraction(asof_, asof_ + tenor));
        if (simTimes.front() != 0.0) {
            simTimes.insert(simTimes.begin(), 0.0);
            quotes.insert(quotes.begin(), quotes.front());
        }
        ssmAvgDayPts = ext::make_shared<SpreadedPriceTermStructure>(initAvgDayPtsh, simTimes, quotes,
            PriceCurveRollDown::Forward, interp);
    } else {
        ssmAvgDayPts = makeInterpolatedPriceCurve(tenors, quotes, dc, initAvgDayPtsh->currency(), interp);
    }

    // Create the intraday power index and add to the market's intradayPowerIndices_.
    Handle<PriceTermStructure> ssmAvgDayPtsh(ssmAvgDayPts);
    auto ssmIpc = ext::make_shared<IntradayPowerPriceTermStructure>(ssmAvgDayPtsh, initIpch->intradayShape());
    Handle<IntradayPowerPriceTermStructure> ssmIpch(ssmIpc);
    auto powerIndex = parseIntradayPowerIndex(name, false, ssmIpch);
    intradayPowerIndices_.try_emplace(std::pair{ Market::defaultConfiguration, name }, powerIndex);

    DLOG("ScenarioSimMarket: finished adding intra-day power curve for " << name);
}

Handle<YieldTermStructure> ScenarioSimMarket::createYts(const string& name, RiskFactorKey::KeyType rfKeyType,
    bool simulate, bool& simDataWritten, const Handle<YieldTermStructure>& initYts, const Calendar& ytsCal,
    const vector<Period>& tenors) {

    QL_REQUIRE(!initYts.empty(), "ScenarioSimMarket: initial market does not provide a yield curve " << name);
    QL_REQUIRE(!tenors.empty(), "ScenarioSimMarket: yield curve tenors were empty for " << name);
    QL_REQUIRE(tenors.front() > 0 * Days, "ScenarioSimMarket: yield curve tenors must not include t=0 for " << name);

    // Yield curve times and dates for the SSM yield curve. The first element is always t=0 and asof_.
    DayCounter dc = initYts->dayCounter();
    vector<Time> yieldCurveTimes(1, 0.0);
    yieldCurveTimes.reserve(1 + tenors.size());
    vector<Date> yieldCurveDates(1, asof_);
    yieldCurveDates.reserve(1 + tenors.size());
    for (const auto& tenor : tenors) {
        yieldCurveDates.push_back(asof_ + tenor);
        yieldCurveTimes.push_back(dc.yearFraction(asof_, yieldCurveDates.back()));
    }

    // Create the discount factor quotes for the SSM yield curve.
    QuoteVec quotes;
    quotes.reserve(yieldCurveTimes.size());

    // The first element is always 1.0 for t = 0.
    quotes.emplace_back(ext::make_shared<SimpleQuote>(1.0));

    // Containers to store the simulation data, i.e., discount factor quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Populate quotes. Also, populate the simulation data containers if the risk factor is simulated.
    for (Size i = 0; i < yieldCurveTimes.size() - 1; ++i) {
        Real val = initYts->discount(yieldCurveDates[i + 1]);
        DLOG("ScenarioSimMarket yield curve " << rfKeyType << " " << name << " discount[" << i << "]=" << val);
        auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 1.0 : val);
        quotes.emplace_back(q);
        if (simulate) {
            RiskFactorKey riskFactorKey(rfKeyType, name, i);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, val);
        }
    }

    // Write the simulation data for the yield curve to the global containers.
    vector<Real> ycSsmTimes(std::next(yieldCurveTimes.begin()), yieldCurveTimes.end());
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { ycSsmTimes });
    simDataWritten = true;

    // Create the SSM yield curve and store it in the global yieldCurves_ container.
    auto ycrd = parseYieldCurveRollDown(parameters_->yieldCurveRollDown());
    Handle<YieldTermStructure> ych(makeYieldCurve(name, useSpreadedTermStructures_, initYts, yieldCurveTimes, quotes,
        dc, ytsCal, parameters_->interpolation(), parameters_->extrapolation(), ycrd, initYts->allowsExtrapolation()));

    return ych;
}

ext::shared_ptr<SwaptionVolatilityStructure> ScenarioSimMarket::createNonSimYieldSwaptionVol(const string& name,
    const Handle<SwaptionVolatilityStructure>& initSvsh, const string& decayMode, bool cubeConfigured,
    bool initIsAtmOrConstant) {

    DLOG("ScenarioSimMarket: dynamic (" << initSvsh->volatilityType() << ") vols ("
        << decayMode << ") for qualifier " << name);

    QL_REQUIRE(!ext::dynamic_pointer_cast<ProxySwaptionVolatility>(*initSvsh), "ScenarioSimMarket: "
        "DynamicSwaptionVolatilityMatrix does not support ProxySwaptionVolatility surface for " << name);

    // Get initial market ATM swaption volatility structure.
    ext::shared_ptr<SwaptionVolatilityStructure> initAtmSvs;
    if (initIsAtmOrConstant) {
        initAtmSvs = *initSvsh;
    } else {
        auto initCubeWithAtm = ext::dynamic_pointer_cast<SwaptionVolCubeWithATM>(*initSvsh);
        QL_REQUIRE(initCubeWithAtm, "ScenarioSimMarket: internal error, expected initial market swaption cube "
            "to be SwaptionVolCubeWithATM but it wasn't for " << name);
        initAtmSvs = *initCubeWithAtm->cube()->atmVol();
    }

    if (cubeConfigured)
        WLOG("ScenarioSimMarket: only ATM portion is considered from init market's cube for " << name);

    // Create the non-simulated SSM swaption volatility structure.
    auto decay = parseDecayMode(decayMode);
    auto ssmSvs = ext::make_shared<QuantExt::DynamicSwaptionVolatilityMatrix>(initAtmSvs, 0, NullCalendar(), decay);
    ssmSvs->setAdjustReferenceDate(false);
    ssmSvs->enableExtrapolation();

    return ssmSvs;
}

ext::shared_ptr<SwapIndex> ScenarioSimMarket::getSsmSwapIndex(const string& swapIndexName,
    RiskFactorKey::KeyType rfKeyType, const string& name, bool simDataWritten, const string& configuration,
    bool& gotException) {

    if (swapIndexName.empty())
        return nullptr;

    ext::shared_ptr<SwapIndex> swapIdx;
    try {
        addSwapIndexToSsm(swapIndexName);
        swapIdx = *swapIndex(swapIndexName, configuration);
    } catch (const std::exception& e) {
        processException(e, name, rfKeyType, simDataWritten);
        gotException = true;
    }

    return swapIdx;
}

pair<ext::shared_ptr<SwapIndex>, ext::shared_ptr<SwapIndex>> ScenarioSimMarket::getSsmSwapIndices(
    const string& swapIndexBase, const string& shortSwapIndexBase, RiskFactorKey::KeyType rfKeyType, const string& name,
    bool simDataWritten, const string& configuration, bool& gotException) {

    pair<ext::shared_ptr<SwapIndex>, ext::shared_ptr<SwapIndex>> indexPair;
    indexPair.first = getSsmSwapIndex(swapIndexBase, rfKeyType, name, simDataWritten, configuration, gotException);
    indexPair.second = getSsmSwapIndex(shortSwapIndexBase, rfKeyType, name, simDataWritten, configuration, gotException);
    return indexPair;
}

ext::shared_ptr<SwaptionVolatilityStructure> ScenarioSimMarket::createSwaptionVol(RiskFactorKey::KeyType rfKeyType,
    const string& name, bool& simDataWritten, const BuildContext& bc, const SwaptionVolBuildContext& ctx) {

    // Determine if normal conversion is needed when getting volatility quotes below.
    bool convertToNormal = ctx.initSvsh->volatilityType() != Normal && (!ctx.simulateAtmOnly || ctx.initIsAtmOrConstant)
        && !useSpreadedTermStructures_;

    // If normal conversion is needed, we need these indices.
    ext::shared_ptr<SwapIndex> swapIndex;
    ext::shared_ptr<SwapIndex> shortSwapIndex;
    if (convertToNormal) {
        swapIndex = *bc.initMarket->swapIndex(ctx.swapIndexBase, bc.configuration);
        shortSwapIndex = *bc.initMarket->swapIndex(ctx.shortSwapIndexBase, bc.configuration);
    }

    // Helper variables.
    Size nOptionTenors = ctx.optionTenors.size();
    Size nUnderlyingTenors = ctx.underlyingTenors.size();
    Size nStrikeSpreads = ctx.strikeSpreads.size();
    DayCounter dc = ctx.initSvsh->dayCounter();
    auto volType = ctx.initSvsh->volatilityType();
    using VolType = QuantLib::VolatilityType;

    // Quotes and values to be populated in loop below.
    QuoteMatrix quotes(nOptionTenors * nUnderlyingTenors, QuoteVec(nStrikeSpreads));
    QuoteMatrix atmQuotes(nOptionTenors, QuoteVec(nUnderlyingTenors));
    ValueMatrix shifts(nOptionTenors, ValueVec(nUnderlyingTenors, 0.0));

    // Containers to store the swaption volatility quote and value for each cube node.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Option tenor times and underlying swap lengths needed for coordinates.
    vector<Time> optionTimes;
    optionTimes.reserve(nOptionTenors);
    vector<Real> underlyingLengths;
    underlyingLengths.reserve(nUnderlyingTenors);

    // Main loop to populate quotes, atmQuotes and shifts. Also populate vectors used for coordinates.
    for (Size k = 0; k < nStrikeSpreads; ++k) {
        for (Size i = 0; i < nOptionTenors; ++i) {

            const Period& optionTenor = ctx.optionTenors[i];
            if (k == 0) {
                Date optionDate = ctx.initSvsh->optionDateFromTenor(optionTenor);
                optionTimes.push_back(ctx.initSvsh->timeFromReference(optionDate));
            }

            for (Size j = 0; j < nUnderlyingTenors; ++j) {

                const Period& underlyingTenor = ctx.underlyingTenors[j];
                if (k == 0 && i == 0)
                    underlyingLengths.push_back(ctx.initSvsh->swapLength(underlyingTenor));

                // Strike is Null<Real>() to query ATM vol else ATM strike + configured strike spread.
                Real strike = Null<Real>();
                if (!ctx.simulateAtmOnly && ctx.initCube)
                    strike = ctx.initCube->atmStrike(optionTenor, underlyingTenor) + ctx.strikeSpreads[k];

                // Volatility value, converted to Normal if requested.
                Real vol = ctx.initSvsh->volatility(optionTenor, underlyingTenor, strike, true);
                if (convertToNormal) {
                    Real shift = ctx.initSvsh->shift(optionTenor, underlyingTenor);
                    vol = QuantExt::convertSwaptionVolatility(asof_, optionTenor, underlyingTenor, swapIndex,
                        shortSwapIndex, dc, ctx.strikeSpreads[k], vol, volType, shift, VolType::Normal, 0.0);
                }

                // Create quote and add to quotes.
                auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
                Handle<Quote> hq(q);
                quotes[i * nUnderlyingTenors + j][k] = hq;

                // Add to SSM quote containers.
                Size idx = i * nUnderlyingTenors * nStrikeSpreads + j * nStrikeSpreads + k;
                RiskFactorKey riskFactorKey(rfKeyType, name, idx);
                simDataTmp.try_emplace(riskFactorKey, q);
                if (useSpreadedTermStructures_)
                    absoluteSimDataTmp.try_emplace(riskFactorKey, vol);

                // Deal with ATM slice.
                if (k == ctx.atmStrikeSpreadIdx) {
                    atmQuotes[i][j] = hq;
                    if (!convertToNormal && volType == VolType::ShiftedLognormal)
                        shifts[i][j] = ctx.initSvsh->shift(optionTenor, underlyingTenor);
                    DLOG("ATM vol at " << optionTenor << "/" << underlyingTenor << " is " << vol
                        << ", shift is " << shifts[i][j] << ", (name, index) = (" << name << "," << idx << ")");
                } else {
                    DLOG("Smile vol at " << optionTenor << "/" << underlyingTenor << "/" << ctx.strikeSpreads[k]
                        << " is " << vol << ", (name, index) = (" << name << "," << idx << ")");
                }
            }
        }
    }

    // Write the simulation data for the swaption volatility structure to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name,
        { optionTimes, underlyingLengths, ctx.strikeSpreads });
    simDataWritten = true;

    // Create the SSM swaption volatility structure.
    if (useSpreadedTermStructures_) {
        // SSM swap indices.
        auto [ssmSwapIndex, ssmShortSwapIndex] = getSsmSwapIndices(ctx.swapIndexBase, ctx.shortSwapIndexBase,
            rfKeyType, name, simDataWritten, bc.configuration, ctx.gotException);

        // Initial market swap indices.
        ext::shared_ptr<SwapIndex> initSwapIndex;
        if (!ctx.swapIndexBase.empty())
            initSwapIndex = *bc.initMarket->swapIndex(ctx.swapIndexBase, bc.configuration);
        ext::shared_ptr<SwapIndex> initShortSwapIndex;
        if (!ctx.shortSwapIndexBase.empty())
            initShortSwapIndex = *bc.initMarket->swapIndex(ctx.shortSwapIndexBase, bc.configuration);

        bool stickyAbsMoney = ctx.stickyness == Stickyness::StickyMoneyness;
        auto ycrd = parseYieldCurveRollDown(parameters_->yieldCurveRollDown());
        auto decay = parseDecayMode(ctx.decayMode);

        return ext::make_shared<SpreadedSwaptionVolatility>(ctx.initSvsh, ctx.optionTenors, ctx.underlyingTenors,
            ctx.strikeSpreads, quotes, initSwapIndex, initShortSwapIndex, ssmSwapIndex, ssmShortSwapIndex,
            stickyAbsMoney, decay, ycrd);

    } else {

        ext::shared_ptr<SwaptionVolatilityStructure> ssmSvs;

        bool flatExtrap = true;
        auto volType = convertToNormal ? VolType::Normal : ctx.initSvsh->volatilityType();

        auto ssmAtm = ext::make_shared<SwaptionVolatilityMatrix>(ctx.initSvsh->calendar(),
            ctx.initSvsh->businessDayConvention(), ctx.optionTenors, ctx.underlyingTenors, atmQuotes,
            ctx.initSvsh->dayCounter(), flatExtrap, volType, shifts);
        ssmAtm->enableExtrapolation();

        if (ctx.simulateAtmOnly) {
            if (ctx.initIsAtmOrConstant) {
                ssmSvs = ssmAtm;
            } else {
                // floating reference date matrix in sim market. If we have a cube, we keep the vol spreads constant 
                // under scenarios. Notice that the cube is from todaysmarket, so it has a fixed reference date, which 
                // means that we keep the smiles constant in terms of vol spreads when moving forward in time. Notice 
                // also that the volatility will be "sticky strike", i.e. it will not react to changes in the ATM level.
                Handle<SwaptionVolatilityStructure> ssmAtmh(ssmAtm);
                ssmSvs = ext::make_shared<SwaptionVolatilityConstantSpread>(ssmAtmh, ctx.initSvsh);
            }
        } else if (ctx.cubeConfigured) {
            // Create SSM cube.
            Handle<SwaptionVolatilityStructure> ssmAtmh(ssmAtm);
            const auto& initSwapIndex = *bc.initMarket->swapIndex(ctx.swapIndexBase, bc.configuration);
            const auto& initShortSwapIndex = *bc.initMarket->swapIndex(ctx.shortSwapIndexBase, bc.configuration);
            bool vwSmileFit = false;
            bool volsAreSpreads = false;
            auto ssmCube = ext::make_shared<SwaptionVolCube2>(ssmAtmh, ctx.optionTenors, ctx.underlyingTenors,
                ctx.strikeSpreads, quotes, initSwapIndex, initShortSwapIndex, vwSmileFit, flatExtrap, volsAreSpreads);
            ssmCube->setAdjustReferenceDate(false);
            // Final SSM structure.
            ssmSvs = ext::make_shared<SwaptionVolCubeWithATM>(ssmCube);
        } else {
            ssmSvs = ssmAtm;
        }

        return ssmSvs;
    }
}

ext::shared_ptr<SwaptionVolatilityStructure> ScenarioSimMarket::createSwaptionVolSabr(RiskFactorKey::KeyType rfKeyType,
    const string& name, bool& simDataWritten, const BuildContext& bc, const SwaptionVolBuildContext& ctx) {

    // Note: when rewriting the original code, one of the conditions in setting `convertToNormal` was 
    // `(!simulateAtmOnly || isAtm)`. This is `false` for StickySABR because simulateAtmOnly must be true and the 
    // initial market surface must be a SABR cube. So `convertToNormal` is not considered in this method.

    // Some initial validation.
    auto initSabrCube = ext::dynamic_pointer_cast<SwaptionSabrCube>(ctx.initCube);
    QL_REQUIRE(initSabrCube, "ScenarioSimMarket: StickySABR simulation for " << name
        << " requires a SABR cube in the initial market");
    // Note: simulateAtmOnly means that the strikeSpreads vector has already been checked and is {0}.
    QL_REQUIRE(ctx.simulateAtmOnly, "ScenarioSimMarket: StickySABR simulation for " << name
        << " requires simulateAtmOnly set to true");

    // Helper variables.
    Size nOptionTenors = ctx.optionTenors.size();
    Size nUnderlyingTenors = ctx.underlyingTenors.size();
    DayCounter dc = ctx.initSvsh->dayCounter();
    auto volType = ctx.initSvsh->volatilityType();
    using VolType = QuantLib::VolatilityType;

    // To store the ATM swaption volatility quotes. May need to be reshaped when creating structures below.
    QuoteVec quotes;
    quotes.reserve(nOptionTenors * nUnderlyingTenors);

    // Indexing function for the matrix of ATM quotes where i is option tenor index and j is underlying tenor index.
    auto idxFn = [nUnderlyingTenors](Size i, Size j) {
        return i * nUnderlyingTenors + j;
    };

    // Store the ATM values and shifts for each option tenor and underlying tenor.
    ValueMatrix absAtmValues(nOptionTenors, ValueVec(nUnderlyingTenors, 0.0));
    ValueMatrix shifts(nOptionTenors, ValueVec(nUnderlyingTenors, 0.0));

    // Containers to store the swaption volatility quote and value for each cube node.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Option tenor times and underlying swap lengths needed for coordinates.
    vector<Time> optionTimes;
    optionTimes.reserve(nOptionTenors);
    vector<Real> underlyingLengths;
    underlyingLengths.reserve(nUnderlyingTenors);

    // Main loop to populate quotes, atmQuotes and shifts. Also populate vectors used for coordinates.
    for (Size i = 0; i < nOptionTenors; ++i) {

        const Period& optionTenor = ctx.optionTenors[i];
        Date optionDate = ctx.initSvsh->optionDateFromTenor(optionTenor);
        optionTimes.push_back(ctx.initSvsh->timeFromReference(optionDate));

        for (Size j = 0; j < nUnderlyingTenors; ++j) {

            const Period& underlyingTenor = ctx.underlyingTenors[j];
            if (i == 0)
                underlyingLengths.push_back(ctx.initSvsh->swapLength(underlyingTenor));

            // ATM volatility value.
            Real strike = Null<Real>();
            Real vol = ctx.initSvsh->volatility(optionTenor, underlyingTenor, strike, true);

            // Create quote and add to quotes.
            auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
            quotes.emplace_back(q);
            absAtmValues[i][j] = vol;
            if (volType == VolType::ShiftedLognormal)
                shifts[i][j] = ctx.initSvsh->shift(optionTenor, underlyingTenor);

            // Add to SSM quote containers.
            Size idx = idxFn(i, j);
            RiskFactorKey riskFactorKey(rfKeyType, name, idx);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, vol);

            DLOG("ATM vol at " << optionTenor << "/" << underlyingTenor << " is " << vol << ", shift is "
                << shifts[i][j] << ", (name, index) = (" << name << "," << idx << ")");
        }
    }

    // Write the simulation data for the swaption volatility structure to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name,
        { optionTimes, underlyingLengths, ctx.strikeSpreads });
    simDataWritten = true;

    // Initial market SABR cube's strike spreads.
    const vector<Real>& sabrStrikeSpreads = initSabrCube->strikeSpreads();
    Size nSabrStrikeSpreads = sabrStrikeSpreads.size();

    // Populate a matrix of SABR vol spread quotes.
    QuoteMatrix volSpreadsSabr(nOptionTenors * nUnderlyingTenors, QuoteVec(nSabrStrikeSpreads));
    for (Size k = 0; k < nSabrStrikeSpreads; ++k) {
        for (Size i = 0; i < nOptionTenors; ++i) {
            const Period& optionTenor = ctx.optionTenors[i];
            for (Size j = 0; j < nUnderlyingTenors; ++j) {
                const Period& underlyingTenor = ctx.underlyingTenors[j];
                Real strike = ctx.initCube->atmStrike(optionTenor, underlyingTenor) + sabrStrikeSpreads[k];
                Real vol = ctx.initSvsh->volatility(optionTenor, underlyingTenor, strike, true);
                Real volSpread = vol - absAtmValues[i][j];
                Size idx = idxFn(i, j);
                volSpreadsSabr[idx][k] = Handle<Quote>(ext::make_shared<SimpleQuote>(volSpread));
                DLOG("VolSpread at " << ctx.optionTenors[i] << "/" << ctx.underlyingTenors[j] <<
                    "/" << sabrStrikeSpreads[k] << " is " << volSpread << ", name = " << name);
            }
        }
    }

    // Create the SSM ATM structure that will feed the SSM SABR cube below.
    ext::shared_ptr<SwaptionVolatilityStructure> ssmAtmSvs;
    if (useSpreadedTermStructures_) {

        // Need to reshape the quote handles for the constructor below.
        QuoteMatrix quotesReshaped;
        quotesReshaped.reserve(quotes.size());
        for (const auto& q : quotes)
            quotesReshaped.push_back({ q });

        // Base on SABR cube's ATM vol.
        Handle<SwaptionVolatilityStructure> baseSvsh(*initSabrCube->atmVol());

        // This `unused` is the stickyAbsMoneyness parameter. Not applicable here because ATM only.
        // Remember, ctx.strikeSpreads is { 0.0 } in this method.
        bool unused = false;
        auto decay = parseDecayMode(ctx.decayMode);
        auto ycrd = parseYieldCurveRollDown(parameters_->yieldCurveRollDown());

        ssmAtmSvs = ext::make_shared<SpreadedSwaptionVolatility>(baseSvsh, ctx.optionTenors, ctx.underlyingTenors,
            ctx.strikeSpreads, quotesReshaped, nullptr, nullptr, nullptr, nullptr, unused, decay, ycrd);

    } else {

        // Need to reshape the quotes for the constructor below.
        QuoteMatrix quotesReshaped(nOptionTenors, QuoteVec(nUnderlyingTenors));
        for (Size i = 0; i < nOptionTenors; ++i) {
            for (Size j = 0; j < nUnderlyingTenors; ++j) {
                quotesReshaped[i][j] = quotes[idxFn(i, j)];
            }
        }

        // Create ATM structure from the reshaped quotes.
        bool flatExtrapolation = true;
        ssmAtmSvs = ext::make_shared<SwaptionVolatilityMatrix>(ctx.initSvsh->calendar(),
            ctx.initSvsh->businessDayConvention(), ctx.optionTenors, ctx.underlyingTenors, quotesReshaped,
            ctx.initSvsh->dayCounter(), flatExtrapolation, ctx.initSvsh->volatilityType(), shifts);

    }

    ssmAtmSvs->setAdjustReferenceDate(false);
    ssmAtmSvs->enableExtrapolation();

    // Create the SSM SABR cube using `ssmAtmSvs`.
    auto ssmMpd = createSsmSabrParamData(initSabrCube->initialModelParameters(),
        ctx.optionTenors, ctx.underlyingTenors);

    bool stickySabr = true;
    const auto& initSwapIndex = *bc.initMarket->swapIndex(ctx.swapIndexBase, bc.configuration);
    const auto& initShortSwapIndex = *bc.initMarket->swapIndex(ctx.shortSwapIndexBase, bc.configuration);

    Handle<SwaptionVolatilityStructure> ssmAtmSvsh(ssmAtmSvs);
    auto ssmSabrCube = ext::make_shared<SwaptionSabrCube>(ssmAtmSvsh, ctx.optionTenors, ctx.underlyingTenors,
        ctx.optionTenors, ctx.underlyingTenors, sabrStrikeSpreads, volSpreadsSabr, initSwapIndex, initShortSwapIndex,
        initSabrCube->modelVariant(), initSabrCube->volatilityType(), ssmMpd, initSabrCube->modelShift(),
        initSabrCube->outputShift(), initSabrCube->maxCalibrationAttempts(), initSabrCube->exitEarlyErrorThreshold(),
        initSabrCube->maxAcceptableError(), stickySabr);
    ssmSabrCube->setAdjustReferenceDate(false);
    ssmSabrCube->enableExtrapolation();

    ext::shared_ptr<SwaptionVolatilityStructure> ssmSvs = ext::make_shared<SwaptionVolCubeWithATM>(ssmSabrCube);

    // If initial market swaption volatility structure was a proxy, wrap the SSM SABR structure also.
    if (ctx.initProxy) {
        ssmSvs->setAdjustReferenceDate(false);
        ssmSvs->enableExtrapolation();
        Handle<SwaptionVolatilityStructure> ssmSvsh(ssmSvs);
        ssmSvs = ext::make_shared<ProxySwaptionVolatility>(ssmSvsh, ctx.initProxy->baseSwapIndexBase(),
            ctx.initProxy->baseShortSwapIndexBase(), initSwapIndex, initShortSwapIndex);
    }

    return ssmSvs;
}

ScenarioSimMarket::CapFloorConventions ScenarioSimMarket::getCapFloorConventions(const string& name,
    const CurveConfigurations& curveConfigs, const ext::shared_ptr<IborIndex>& index) const
{
    CapFloorConventions result;

    // Try to get the relevant cap floor curve configuration.
    ext::shared_ptr<CapFloorVolatilityCurveConfig> config;
    if (curveConfigs.hasCapFloorVolCurveConfig(name)) {
        config = curveConfigs.capFloorVolCurveConfig(name);
    } else if (index) {
        const auto& ccy = index->currency().code();
        if (curveConfigs.hasCapFloorVolCurveConfig(ccy))
            config = curveConfigs.capFloorVolCurveConfig(ccy);
    }

    // If we got a curve configuration above, populate some information from it.
    if (config) {
        result.settleDays = config->settleDays();
        result.onSettlementDays = config->onCapSettlementDays();
    }

    // If we have an IR index, populate some information from it.
    if (index) {
        result.indexCalendar = index->fixingCalendar();
        result.isOis = ext::dynamic_pointer_cast<OvernightIndex>(index) != nullptr;
    }

    return result;
}

vector<Date> ScenarioSimMarket::getOptionDates(const vector<Period>& optionTenors,
    const ext::shared_ptr<IborIndex>& index, const CapFloorConventions& conv,
    const ext::shared_ptr<OptionletVolatilityStructure>& baseOvs, const Period& rateCompPeriod,
    const std::string& name) const
{
    vector<Date> optionDates(optionTenors.size());

    // Deal with the simple case first and return.
    if (!parameters_->capFloorVolAdjustOptionletPillars() || !index) {
        for (Size i = 0; i < optionTenors.size(); ++i) {
            optionDates[i] = baseOvs->optionDateFromTenor(optionTenors[i]);
            if (!conv.indexCalendar.empty())
                optionDates[i] = conv.indexCalendar.adjust(optionDates[i]);
            DLOG("Option [tenor, date] pair is [" << optionTenors[i] << ", " << io::iso_date(optionDates[i]) << "]");
        }
        return optionDates;
    }

    // More involved case where we need to adjust the optionlet pillars.
    ext::shared_ptr<OvernightIndex> onIndex;
    if (conv.isOis)
        onIndex = ext::static_pointer_cast<OvernightIndex>(index);

    for (Size i = 0; i < optionTenors.size(); ++i) {
        if (conv.isOis) {
            // Create a cap, on overnight indexed coupons, with the relevant option tenor.
            Leg capFloor = MakeOISCapFloor(CapFloor::Cap, optionTenors[i], onIndex, rateCompPeriod, 0.0)
                .withTelescopicValueDates(true)
                .withSettlementDays(conv.onSettlementDays);

            if (capFloor.empty()) {
                optionDates[i] = asof_ + 1;
            } else {
                // Get the last coupon of the cap and use its fixing date as the optionlet pillar.
                auto cpn = ext::dynamic_pointer_cast<QuantExt::CappedFlooredOvernightIndexedCoupon>(capFloor.back());
                QL_REQUIRE(cpn, "ScenarioSimMarket: internal error, could not cast to "
                    "CappedFlooredOvernightIndexedCoupon when building optionlet vol for '" << name <<
                    "' with overnight index '" << onIndex->name() << "'");
                auto und = cpn->underlying();
                auto d = baseOvs->useEffectiveVolatility() ? und->fixingDateNoCutoff() : und->fixingDates().front();
                optionDates[i] = std::max(asof_ + 1, d);
            }
        } else {
            // Create a cap, on ibor coupons, with the relevant option tenor.
            // Use the fixing date of the last coupon as the optionlet pillar.
            ext::shared_ptr<CapFloor> capFloor = MakeCapFloor(CapFloor::Cap, optionTenors[i], index, 0.0, 0 * Days);
            if (capFloor->floatingLeg().empty()) {
                optionDates[i] = asof_ + 1;
            } else {
                optionDates[i] = std::max(asof_ + 1, capFloor->lastFloatingRateCoupon()->fixingDate());
            }
        }

        // Check that the option dates are increasing.
        QL_REQUIRE(i == 0 || optionDates[i] > optionDates[i - 1], "ScenarioSimMarket: got non-increasing option dates "
            << optionDates[i - 1] << ", " << optionDates[i] << " for tenors " << optionTenors[i - 1] << ", " <<
            optionTenors[i] << " for index " << index->name());

        DLOG("Option [tenor, date] pair is [" << optionTenors[i] << ", " << io::iso_date(optionDates[i]) << "]");
    }

    return optionDates;
}

vector<Rate> ScenarioSimMarket::getAtmStrikes(const vector<Period>& optionTenors, const vector<Date>& optionDates,
    const ext::shared_ptr<IborIndex>& index, const CapFloorConventions& conv, const Period& rateCompPeriod,
    const std::string& name, const string& configuration, const ext::shared_ptr<Market>& initMarket) const
{
    vector<Rate> result(optionTenors.size());

    QL_REQUIRE(index, "ScenarioSimMarket: expected ibor index for cap floor config " << name <<
        " or a curve config for a ccy");

    // Get the IR index from the initial market.
    auto oreIndexName = IndexNameTranslator::instance().oreName(index->name());
    const auto& initMktIndex = *initMarket->iborIndex(oreIndexName, configuration);

    // If using the term cap ATM rate is configured, caculate the ATM rates and return.
    if (parameters_->capFloorVolUseCapAtm()) {
        QL_REQUIRE(!conv.isOis, "ScenarioSimMarket: capFloorVolUseCapATM not supported for OIS indices (" <<
            initMktIndex->name() << ")");
        const auto& ccy = initMktIndex->currency().code();
        const auto& discTs = **initMarket->discountCurve(ccy, configuration);
        for (Size i = 0; i < optionTenors.size(); ++i) {
            ext::shared_ptr<CapFloor> cap = MakeCapFloor(CapFloor::Cap, optionTenors[i], initMktIndex, 0.0, 0 * Days);
            result[i] = cap->atmRate(discTs);
        }
        return result;
    }

    // If not an OIS index, the ATM rate is simple i.e. the Ibor index fixing on the optionlet date.
    if (!conv.isOis) {
        for (Size i = 0; i < optionTenors.size(); ++i)
            result[i] = initMktIndex->fixing(optionDates[i]);
        return result;
    }

    // Deal with the case now of ATM strikes for optionlet on OIS coupon.
    ext::shared_ptr<OvernightIndex> onIndex = ext::static_pointer_cast<OvernightIndex>(initMktIndex);
    for (Size i = 0; i < optionTenors.size(); ++i) {

        Leg capFloor = MakeOISCapFloor(CapFloor::Cap, optionTenors[i], onIndex, rateCompPeriod, 0.0)
            .withTelescopicValueDates(true)
            .withSettlementDays(conv.onSettlementDays);

        if (capFloor.empty()) {
            result[i] = initMktIndex->fixing(optionDates[i]);
        } else {
            // Get the last coupon of the cap and use its fixing date as the optionlet pillar.
            auto cpn = ext::dynamic_pointer_cast<QuantExt::CappedFlooredOvernightIndexedCoupon>(capFloor.back());
            QL_REQUIRE(cpn, "ScenarioSimMarket: internal error, could not cast to "
                "CappedFlooredOvernightIndexedCoupon when building optionlet vol for '" << name <<
                "' with overnight index '" << onIndex->name() << "'");
            result[i] = cpn->underlying()->rate();
        }
    }
    return result;
}

vector<Real> ScenarioSimMarket::getProxyAdjustments(const vector<Period>& optionTenors, const vector<Date>& optionDates,
    const ext::shared_ptr<ProxyOptionletVolatility>& proxy) const
{
    vector<Real> result(optionTenors.size());
    for (Size i = 0; i < optionTenors.size(); ++i) {
        Real base = proxy->getAtmLevel(optionDates[i], proxy->baseIndex(), proxy->baseRateComputationPeriod());
        DLOG("Base ATM level from proxy for option tenor " << optionTenors[i] << " is " << base);
        Real target = proxy->getAtmLevel(optionDates[i], proxy->targetIndex(), proxy->targetRateComputationPeriod());
        DLOG("Target ATM level from proxy for option tenor " << optionTenors[i] << " is " << target);
        result[i] = base - target;
        DLOG("Adjusted strikes for option tenor " << optionTenors[i] << " by proxy adjustment of " << result[i]);
    }
    return result;
}

Handle<OptionletVolatilityStructure> ScenarioSimMarket::createOptionletVolStrikes(RiskFactorKey::KeyType rfKeyType,
    const string& name, bool& simDataWritten, const BuildContext& bc, const ext::shared_ptr<IborIndex>& index,
    const Handle<OptionletVolatilityStructure>& baseOvs, const Period& rateCompPeriod, Stickyness stickyness)
{
    DLOG("ScenarioSimMarket: building simulated optionlet volatility for " << name);

    if (!useSpreadedTermStructures_ && stickyness == Stickyness::StickyMoneyness) {
        QL_FAIL("ScenarioSimMarket: StickyMoneyness not supported when useSpreadedTermStructures is false "
            "when building optionlet volatility for " << name);
    }

    // Some conventions to help with the creation of the cap floor volatility structure.
    CapFloorConventions conventions = getCapFloorConventions(name, bc.curveConfigs, index);

    // Configured tenors and strikes.
    vector<Period> optionTenors = parameters_->capFloorVolExpiries(name);
    vector<Real> configuredStrikes = parameters_->capFloorVolStrikes(name);
    auto nOptTenors = optionTenors.size();

    // Configued strikes may be empty which indicates that an ATM curve has been configured.
    bool isAtm = false;
    vector<Real> strikes = configuredStrikes;
    if (strikes.empty()) {
        QL_REQUIRE(parameters_->capFloorVolIsAtm(name), "ScenarioSimMarket: strikes for " << name <<
            " is empty in simulation parameters so expected its ATM flag to be true.");
        strikes = {0.0};
        isAtm = true;
    }
    auto nStrikes = strikes.size();

    // Get the option dates for the configured tenors.
    vector<Date> optionDates = getOptionDates(optionTenors, index, conventions, *baseOvs, rateCompPeriod, name);

    // Get the ATM strike for each tenor if necessary.
    vector<Rate> atmStrikes;
    if (isAtm) {
        atmStrikes = getAtmStrikes(optionTenors, optionDates, index, conventions, rateCompPeriod, name,
            bc.configuration, bc.initMarket);
    }

    // Elements to be populated in the main loop below.
    QuoteMatrix quotes(nOptTenors, QuoteVec(nStrikes));
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Main loop populating the SSM strikes and quotes.
    for (Size i = 0, counter = 0; i < optionTenors.size(); ++i) {
        for (Size j = 0; j < nStrikes; ++j, ++counter) {
            Real strike = isAtm ? atmStrikes[i] : strikes[j];
            Real vol = baseOvs->volatility(optionDates[i], strike, true);
            DLOG("Vol at [date, strike] pair [" << optionDates[i] << ", " << std::fixed
                << std::setprecision(4) << strike << "] is " << std::setprecision(12) << vol);
            auto quote = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);

            RiskFactorKey rfKey{ rfKeyType, name, counter };
            simDataTmp.emplace(rfKey, quote);
            if (useSpreadedTermStructures_) {
                absoluteSimDataTmp.emplace(rfKey, vol);
            }

            quotes[i][j] = Handle<Quote>(quote);
        }
    }

    // Generate coordinates.
    vector<vector<Real>> coordinates(2);
    for (const auto& optTenor : optionTenors)
        coordinates[0].push_back(baseOvs->timeFromReference(baseOvs->optionDateFromTenor(optTenor)));
    if (isAtm) {
        // This is what was here before but it does not make sense why we would just use the last ATM strike.
        coordinates[1].push_back(atmStrikes.back());
    } else {
        coordinates[1] = strikes;
    }

    // Store the quotes and coordinates.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, coordinates);
    simDataWritten = true;

    // If we have sticky moneyness, we will need to pass in the initial market index and current SSM index below.
    ext::shared_ptr<IborIndex> initMktIndex;
    ext::shared_ptr<IborIndex> ssmIndex;
    if (stickyness == StickyMoneyness) {
        auto oreIndexName = IndexNameTranslator::instance().oreName(index->name());
        initMktIndex = *bc.initMarket->iborIndex(oreIndexName, bc.configuration);
        ssmIndex = *iborIndex(oreIndexName, bc.configuration);
    }

    // Create the SSM optionlet volatility structure.
    Handle<OptionletVolatilityStructure> hOvs;
    if (useSpreadedTermStructures_) {
        auto decayMode = parseDecayMode(parameters_->capFloorVolDecayMode());
        hOvs = Handle<OptionletVolatilityStructure>(ext::make_shared<SpreadedOptionletVolatility2>(
            baseOvs, optionDates, strikes, quotes, decayMode, stickyness, ssmIndex, initMktIndex, rateCompPeriod));
    } else {
        // FIXME: Works as of today only e.g. for sensitivity / scenario analysis.
        // TODO: Build floating reference date StrippedOptionlet class for MC path generators.
        auto optionlet = ext::make_shared<QuantLib::StrippedOptionlet>(conventions.settleDays, baseOvs->calendar(),
            baseOvs->businessDayConvention(), index, optionDates, strikes, quotes, baseOvs->dayCounter(),
            baseOvs->volatilityType(), baseOvs->displacement(), baseOvs->useEffectiveVolatility());

        hOvs = Handle<OptionletVolatilityStructure>(
            ext::make_shared<QuantExt::StrippedOptionletAdapter<LinearFlat, LinearFlat>>(optionlet));
    }

    return hOvs;
}

Handle<OptionletVolatilityStructure> ScenarioSimMarket::createOptionletVolSabr(RiskFactorKey::KeyType rfKeyType,
    const string& name, bool& simDataWritten, const BuildContext& bc, const ext::shared_ptr<IborIndex>& index,
    const Handle<OptionletVolatilityStructure>& baseOvs, const Period& rateCompPeriod,
    const ext::shared_ptr<ProxyOptionletVolatility>& proxy) {

    DLOG("ScenarioSimMarket: building simulated, sticky SABR, optionlet volatility for " << name);

    // We don't continue if the underlying surface is not a SABR surface.
    auto sabrSoab = ext::dynamic_pointer_cast<SabrStrippedOptionletAdapterBase>(*baseOvs);
    QL_REQUIRE(sabrSoab, "ScenarioSimMarket: failed to cast baseOvs to SabrStrippedOptionletAdapterBase for " << name);

    // Make the notation a bit cleaner below.
    using QuoteCol = QuoteVec;

    // Configured tenors.
    vector<Period> optionTenors = parameters_->capFloorVolExpiries(name);
    auto nOptTenors = optionTenors.size();

    // We ignore the strikes for sticky SABR. Log a warning if they are configured.
    vector<Real> configuredStrikes = parameters_->capFloorVolStrikes(name);
    if (configuredStrikes.size() > 1 || (configuredStrikes.size() == 1 && !close(configuredStrikes[0], 0.0))) {
        WLOG("ScenarioSimMarket: ignoring configured strikes for sticky SABR optionlet volatility for " << name <<
            ". This will likely lead to missing / incorrect scenarios in the simulation.");
    }

    // Some conventions to help with the creation of the cap floor volatility structure.
    CapFloorConventions conventions = getCapFloorConventions(name, bc.curveConfigs, index);

    // Get the option dates for the configured tenors.
    vector<Date> optionDates = getOptionDates(optionTenors, index, conventions, *baseOvs, rateCompPeriod, name);

    // Get the ATM strike for each tenor.
    vector<Rate> atmStrikes = getAtmStrikes(optionTenors, optionDates, index, conventions, rateCompPeriod, name,
        bc.configuration, bc.initMarket);

    // If the initial market surface was a proxy volatility surface, calculate a proxy adjustment for each option tenor
    // and apply it to the ATM strikes.
    if (proxy) {
        vector<Real> proxyAdjs = getProxyAdjustments(optionTenors, optionDates, proxy);
        for (Size i = 0; i < atmStrikes.size(); ++i)
            atmStrikes[i] += proxyAdjs[i];
    }

    // Elements to be populated in the main loop below.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;
    // These quotes will be populated and used below if useSpreadedTermStructures_ is true.
    QuoteCol quotes;
    vector<Time> optionTimes;
    // These quotes will be populated and used below if useSpreadedTermStructures_ is false.
    auto sabrSoabStrikes = sabrSoab->optionletStrikes(0);
    QuoteMatrix atmVolRelQuotes;

    // Main loop populating the SSM quotes.
    for (Size i = 0, counter = 0; i < nOptTenors; ++i, ++counter) {
        Real atmVol = baseOvs->volatility(optionDates[i], atmStrikes[i], true);
        DLOG("ATM vol at [date, strike] pair [" << optionDates[i] << ", " << std::fixed
            << std::setprecision(4) << atmStrikes[i] << "] is " << std::setprecision(12) << atmVol);

        ext::shared_ptr<SimpleQuote> quote;
        RiskFactorKey rfKey{ rfKeyType, name, counter };
        if (useSpreadedTermStructures_) {
            quote = ext::make_shared<SimpleQuote>(0.0);
            absoluteSimDataTmp.emplace(rfKey, atmVol);
            quotes.emplace_back(quote);
            optionTimes.push_back(baseOvs->timeFromReference(optionDates[i]));
        } else {
            quote = ext::make_shared<SimpleQuote>(atmVol);
            Handle<Quote> hQuote(quote);
            // Use the strikes from the first optionlet tenor underlying the SABR surface.
            auto& atmVolRelRow = atmVolRelQuotes.emplace_back();
            atmVolRelRow.reserve(sabrSoabStrikes.size());
            for (Size j = 0; j < sabrSoabStrikes.size(); ++j) {
                Rate strike = sabrSoabStrikes[j];
                Real vol = baseOvs->volatility(optionDates[i], strike, true);
                Real volSpread = vol - atmVol;
                DLOG("Vol at [date, strike] pair [" << optionDates[i] << ", " << std::fixed << std::setprecision(4)
                    << strike << "] is " << std::setprecision(12) << vol << " (vol spread = " << volSpread << ")");
                auto atmVolRelQuote = makeDerivedQuotePtr(hQuote, [volSpread](Real x) { return x + volSpread; });
                atmVolRelRow.emplace_back(atmVolRelQuote);
            }
        }

        simDataTmp.emplace(rfKey, quote);
    }

    // Generate coordinates.
    ValueMatrix coordinates(2);
    for (const auto& optTenor : optionTenors)
        coordinates[0].push_back(baseOvs->timeFromReference(baseOvs->optionDateFromTenor(optTenor)));
    // This is what was here before but it does not make sense why we would just use the last ATM strike.
    coordinates[1].push_back(atmStrikes.back());

    // Store the quotes and coordinates.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, coordinates);
    simDataWritten = true;

    // The capFloorVolSmileForwardInteraction will determine how we populate sabrSettings below.
    using FSI = ForwardSmileInteraction;
    const string& fsiStr = parameters_->capFloorVolSmileForwardInteraction(name);
    FSI fsi = parseForwardSmileInteraction(fsiStr);
    if (fsi == FSI::None)
        fsi = FSI::SABR_Standard;
    QL_REQUIRE(fsi == FSI::SABR_Standard || fsi == FSI::SABR_PreserveAtmVolatility, "ScenarioSimMarket: "
        "expected SABR_Standard or SABR_PreserveAtmVolatility but got: " << fsiStr);

    // We have the initial market and SSM index at this point.
    // We will use them below to populate the sabrSettings.
    auto oreIndexName = IndexNameTranslator::instance().oreName(index->name());
    const auto& initMktIndex = *bc.initMarket->iborIndex(oreIndexName, bc.configuration);
    const auto& ssmIndex = *iborIndex(oreIndexName, bc.configuration);

    using SabrSettings = SabrStrippedOptionletAdapterBase::Settings;
    ext::optional<SabrSettings> sabrSettings;
    ext::shared_ptr<QuantLib::StrippedOptionlet> optionlet;
    ext::shared_ptr<IborIndex> iborIndexCalib;
    if (!useSpreadedTermStructures_) {
        // If useSpreadedTermStructures_ is false, we create a new StrippedOptionlet to feed to the SABR surface below.
        optionlet = ext::make_shared<QuantLib::StrippedOptionlet>(conventions.settleDays, baseOvs->calendar(),
            baseOvs->businessDayConvention(), ssmIndex, optionDates, sabrSoabStrikes, atmVolRelQuotes,
            baseOvs->dayCounter(), baseOvs->volatilityType(), baseOvs->displacement(),
            baseOvs->useEffectiveVolatility(), atmStrikes);

        // We need a copy of the SSM index linked to the starting state of its SSM forward curve and that does not 
        // update as the SSM index's forward curve quotes change.
        auto initMktFwdYts = initMktIndex->forwardingTermStructure();
        auto ssmInitFwdYts = copyYieldCurve(oreIndexName, RiskFactorKey::KeyType::IndexCurve,
            initMktFwdYts, initMktIndex->fixingCalendar());
        auto ssmInitIndex = ssmIndex->clone(ssmInitFwdYts);

        // Population of sabrSettings.
        if (fsi == FSI::SABR_Standard) {
            // We do not want to trigger recalibrations when the SSM index's forward curve changes.
            iborIndexCalib = ssmInitIndex;
            // We pass the SSM Ibor index into the SSM SABR surface below for reading / querying volatilities i.e. set 
            // `iborIndexRead` equal to it. It will react to changes in the index's forward curve giving the SABR 
            // adjusted delta. `iborIndexAtmVol` is nullptr as we don't need it for SABR_Standard.
            sabrSettings = SabrSettings{ ssmIndex, nullptr };
        } else if (fsi == FSI::SABR_PreserveAtmVolatility) {
            // We want to trigger recalibrations when the SSM index's forward curve changes.
            // Note the recalibrations are set in tryCreateSabrAdapter to only re-imply alpha.
            iborIndexCalib = ssmIndex;
            // Don't need special index for reading volatilities => set `iborIndexRead` to nullptr. It will default to 
            // using the main calibration index, here the SSM index.
            // We set `iborIndexAtmVol` to the initial "frozen" SSM index so that we will read the same ATM 
            // volatilities when the SSM index's forward curve changes and triggers a recalibration.
            sabrSettings = SabrSettings{ nullptr, ssmInitIndex };
        }

    } else {
        // If useSpreadedTermStructures_ is true, we reuse the initial market's SABR StrippedOptionletBase.
        // So, we purposely leave optionlet as a null pointer and let tryCreateSabrAdapter deal with it.

        // Population of sabrSettings.
        if (fsi == FSI::SABR_Standard) {
            // We do not want to trigger recalibrations when the SSM index's forward curve changes.
            iborIndexCalib = initMktIndex;
            // We pass the SSM Ibor index into the SSM SABR surface below for reading / querying volatilities i.e. set 
            // `iborIndexRead` equal to it. It will react to changes in the index's forward curve giving the SABR 
            // adjusted delta. `iborIndexAtmVol` is nullptr as we don't need it for SABR_Standard.
            sabrSettings = SabrSettings{ ssmIndex, nullptr };
        } else if (fsi == FSI::SABR_PreserveAtmVolatility) {
            // We want to trigger recalibrations when the SSM index's forward curve changes.
            // Note the recalibrations are set in tryCreateSabrAdapter to only re-imply alpha.
            iborIndexCalib = ssmIndex;
            // Don't need special index for reading volatilities => set `iborIndexRead` to nullptr. It will default to 
            // using the main calibration index, here the SSM index.
            // We set `iborIndexAtmVol` to the initial market index so that we will read the same ATM volatilities 
            // when the SSM index's forward curve changes and triggers a recalibration.
            sabrSettings = SabrSettings{ nullptr, initMktIndex };
        }
    }

    // Try to create a SabrStrippedOptionletAdapter for the optionlet above.
    RelinkableHandle<OptionletVolatilityStructure> hOvs;
    bool isSuccess = tryCreateSabrAdapter<Linear, LinearFlat, Cubic, CubicFlat, BackwardFlat>(
        hOvs, optionlet, quotes, optionTimes, *baseOvs, name, iborIndexCalib, rateCompPeriod, sabrSettings);
    if (!isSuccess) {
        QL_FAIL("ScenarioSimMarket: expected SabrStrippedOptionletAdapter for stickySabr optionlet vol for name "
            << name << ". T0 cap floor vol surface should be of a SABR variant. "
            << "Supported time interpolators are : Linear, LinearFlat, Cubic, CubicFlat, BackwardFlat.");
    }

    // Wrap the optionlet volatility structure if the initial market structure was a proxy volatility structure.
    if (proxy) {
        DLOG("Wrapping simulated vol structure with ProxyOptionletVolatility for " << name);
        hOvs.linkTo(ext::make_shared<ProxyOptionletVolatility>(hOvs, proxy->baseIndex(),
            proxy->targetIndex(), proxy->baseRateComputationPeriod(), proxy->targetRateComputationPeriod(),
            proxy->scalingFactor()));
    }

    return hOvs;
}

ext::shared_ptr<BlackVolTermStructure> ScenarioSimMarket::createFxVolMoneyness(const FxVolBuildContext& ctx,
    RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten) {

    // Moneyness levels.
    const auto& moneynessLevels = parameters_->fxVolMoneyness(name);
    Size nExpiries = ctx.expiryTimes.size();
    Size nStrikes = moneynessLevels.size();

    // Quote matrix, initialised with empty handles, to be populated below.
    QuoteMatrix quotes(nStrikes, QuoteVec(nExpiries));

    // Containers to store the simulation data, i.e., FX volatility quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    for (Size j = 0; j < nExpiries; j++) {

        const Date& expiryDate = ctx.expiryDates[j];
        Real forward = ctx.spot->value() * ctx.initForTsh->discount(expiryDate) / ctx.initDomTsh->discount(expiryDate);

        for (Size i = 0; i < nStrikes; i++) {

            Real moneyness = moneynessLevels[i];
            Real strike = moneyness * forward;
            Size idx = i * nExpiries + j;

            Volatility vol = ctx.initFxvh->blackVol(expiryDate, strike, true);
            auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
            quotes[i][j] = Handle<Quote>(q);
            RiskFactorKey riskFactorKey(rfKeyType, name, idx);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, vol);
        }
    }

    // Write the simulation data for the FX volatility moneyness surface to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { moneynessLevels, ctx.expiryTimes });
    simDataWritten = true;

    // Create the FX volatility moneyness surface.
    bool stickyStrike = ctx.stickyness == Stickyness::StickyStrike;
    if (useSpreadedTermStructures_) {
        // A new spot quote i.e. does not update as SSM's spot quote updates.
        Handle<Quote> newSpot(ext::make_shared<SimpleQuote>(ctx.spot->value()));
        auto fxvDecay = parseDecayMode(parameters_->fxVolDecayMode());
        return ext::make_shared<SpreadedBlackVolatilitySurfaceMoneynessForward>(ctx.initFxvh, ctx.spot,
            ctx.expiryTimes, moneynessLevels, quotes, newSpot, ctx.initForTsh, ctx.initDomTsh, ctx.ssmForTsh,
            ctx.ssmDomTsh, stickyStrike, fxvDecay);
    } else {
        bool flatExtrapolation = true;
        Calendar cal = ctx.initFxvh->calendar();
        cal = cal.empty() ? NullCalendar() : cal;
        return ext::make_shared<BlackVarianceSurfaceMoneynessForward>(cal, ctx.spot, ctx.expiryTimes, moneynessLevels,
            quotes, ctx.initFxvh->dayCounter(), ctx.ssmForTsh, ctx.ssmDomTsh, stickyStrike, flatExtrapolation);
    }
}

ext::shared_ptr<BlackVolTermStructure> ScenarioSimMarket::createFxVolStdDevs(const FxVolBuildContext& ctx,
    RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten) {

    // Standard deviation levels.
    const auto& stdDevLevels = parameters_->fxVolStdDevs(name);
    Size nExpiries = ctx.expiryTimes.size();
    Size nStrikes = stdDevLevels.size();

    // Create the forwards and the ATM volatilities for each expiry.
    vector<Real> forwards;
    forwards.reserve(nExpiries);
    vector<Real> atmVols;
    atmVols.reserve(nExpiries);
    for (const Date& exDate : ctx.expiryDates) {
        forwards.push_back(ctx.spot->value() * ctx.initForTsh->discount(exDate) / ctx.initDomTsh->discount(exDate));
        atmVols.push_back(ctx.initFxvh->blackVol(exDate, forwards.back()));
    }

    // Need forward curve and ATM vol curve for the function call below.
    auto forwardCurve = Linear().interpolate(ctx.expiryTimes.begin(), ctx.expiryTimes.end(), forwards.begin());
    auto atmVolCurve = Linear().interpolate(ctx.expiryTimes.begin(), ctx.expiryTimes.end(), atmVols.begin());

    // Populate matrix of _absolute_ quotes.
    QuoteMatrix absQuotes(nStrikes, QuoteVec(nExpiries));
    BlackVarianceSurfaceStdDevs::populateVolMatrix(ctx.initFxvh, absQuotes, ctx.expiryTimes,
        stdDevLevels, forwardCurve, atmVolCurve);

    // Populate matrix of SSM quotes.
    QuoteMatrix quotes = absQuotes;
    if (useSpreadedTermStructures_) {
        for (Size i = 0; i < nStrikes; ++i)
            for (Size j = 0; j < nExpiries; ++j)
                quotes[i][j] = Handle<Quote>(ext::make_shared<SimpleQuote>(0.0));
    }

    // Store the simulation data, i.e., FX volatility quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;
    for (Size j = 0; j < nExpiries; ++j) {
        for (Size i = 0; i < nStrikes; ++i) {
            Size idx = i * nExpiries + j;
            RiskFactorKey riskFactorKey(rfKeyType, name, idx);
            simDataTmp.try_emplace(riskFactorKey, ext::dynamic_pointer_cast<SimpleQuote>(*quotes[i][j]));
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, absQuotes[i][j]->value());
        }
    }

    // Write the simulation data for the FX volatility std dev surface to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { stdDevLevels, ctx.expiryTimes });
    simDataWritten = true;

    // Create the FX volatility standard deviations surface.
    bool stickyStrike = ctx.stickyness == Stickyness::StickyStrike;
    if (useSpreadedTermStructures_) {
        // A new spot quote i.e. does not update as SSM's spot quote updates.
        Handle<Quote> newSpot(ext::make_shared<SimpleQuote>(ctx.spot->value()));
        auto fxvDecay = parseDecayMode(parameters_->fxVolDecayMode());
        return ext::make_shared<SpreadedBlackVolatilitySurfaceStdDevs>(ctx.initFxvh, ctx.spot, ctx.expiryTimes,
            stdDevLevels, quotes, newSpot, ctx.initForTsh, ctx.initDomTsh, ctx.ssmForTsh, ctx.ssmDomTsh,
            stickyStrike, fxvDecay);
    } else {
        bool flatExtrapolation = true;
        Calendar cal = ctx.initFxvh->calendar();
        cal = cal.empty() ? NullCalendar() : cal;
        return ext::make_shared<BlackVarianceSurfaceStdDevs>(cal, ctx.spot, ctx.expiryTimes, stdDevLevels, quotes,
            ctx.initFxvh->dayCounter(), *fxIndex(name), stickyStrike, flatExtrapolation);
    }
}

ext::shared_ptr<BlackVolTermStructure> ScenarioSimMarket::createFxVolCurve(const FxVolBuildContext& ctx,
    RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten) {

    // Containers to store the simulation data, i.e., FX volatility quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Quote vector to be populated below.
    QuoteVec quotes;
    quotes.reserve(ctx.expiryTimes.size());

    for (Size j = 0; j < ctx.expiryTimes.size(); j++) {
        const Date& expiryDate = ctx.expiryDates[j];
        Real forward = ctx.spot->value() * ctx.initForTsh->discount(expiryDate) / ctx.initDomTsh->discount(expiryDate);
        Volatility vol = ctx.initFxvh->blackVol(expiryDate, forward, true);
        auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
        quotes.emplace_back(q);
        RiskFactorKey riskFactorKey(rfKeyType, name, j);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, vol);
    }

    // Write the simulation data for the FX volatility curve to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { ctx.expiryTimes });
    simDataWritten = true;

    // Create the FX volatility curve.
    if (useSpreadedTermStructures_) {
        // If simulate atm only is false, we use the ATM slice from the initial FX vol surface only.
        // The smile dynamics is sticky strike here always, assuming t0 is a surface.
        auto fxvDecay = parseDecayMode(parameters_->fxVolDecayMode());
        bool useAtmReferenceVolsOnly = !parameters_->simulateFxVolATMOnly();
        return ext::make_shared<SpreadedBlackVolatilityCurve>(ctx.initFxvh, ctx.expiryTimes, quotes,
            useAtmReferenceVolsOnly, fxvDecay);
    } else {
        bool requireMonotoneVariance = false;
        auto atmCurve = ext::make_shared<BlackVarianceCurve3>(0, NullCalendar(), ctx.initFxvh->businessDayConvention(),
            ctx.initFxvh->dayCounter(), ctx.expiryTimes, quotes, requireMonotoneVariance);
        if (parameters_->simulateFxVolATMOnly()) {
            // if we have a surface but are only simulating atm vols we wrap the atm curve and the full t0 surface
            Handle<BlackVolTermStructure> atmCurveHandle(atmCurve);
            return ext::make_shared<BlackVolatilityConstantSpread>(atmCurveHandle, ctx.initFxvh);
        } else {
            return atmCurve;
        }
    }
}

ext::shared_ptr<BlackVolTermStructure> ScenarioSimMarket::createEquityVolMoneyness(const EquityVolBuildContext& ctx,
    RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten) {

    // Moneyness levels.
    const auto& moneynessLevels = parameters_->equityVolMoneyness(name);
    Size nExpiries = ctx.expiryTimes.size();
    Size nStrikes = moneynessLevels.size();

    // Quote matrix, initialised with empty handles, to be populated below.
    QuoteMatrix quotes(nStrikes, QuoteVec(nExpiries));

    // Containers to store the simulation data, i.e., equity volatility quote and value for each strike and tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    for (Size j = 0; j < nExpiries; j++) {

        const Date& expiryDate = ctx.expiryDates[j];
        Real forward = ctx.ssmEqIndexh->forecastFixing(expiryDate);

        for (Size i = 0; i < nStrikes; i++) {

            Real moneyness = moneynessLevels[i];
            Real strike = moneyness * forward;
            Size idx = i * nExpiries + j;

            Volatility vol = ctx.initEqvh->blackVol(expiryDate, strike);
            auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
            quotes[i][j] = Handle<Quote>(q);
            RiskFactorKey riskFactorKey(rfKeyType, name, idx);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, vol);
        }
    }

    // Write the simulation data for the equity volatility moneyness surface to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { moneynessLevels, ctx.expiryTimes });
    simDataWritten = true;

    // Create the equity volatility moneyness surface.
    const Handle<Quote>& spot = ctx.ssmEqIndexh->equitySpot();
    bool stickyStrike = ctx.stickyness == Stickyness::StickyStrike;
    if (useSpreadedTermStructures_) {
        // A new spot quote i.e. does not update as SSM's spot quote updates.
        Handle<Quote> newSpot(ext::make_shared<SimpleQuote>(spot->value()));
        auto eqvDecay = parseDecayMode(parameters_->equityVolDecayMode());
        return ext::make_shared<SpreadedBlackVolatilitySurfaceMoneynessForward>(ctx.initEqvh, spot, ctx.expiryTimes,
            moneynessLevels, quotes, newSpot, ctx.initDividendTsh, ctx.initForecastTsh, ctx.ssmDividendTsh,
            ctx.ssmForecastTsh, stickyStrike, eqvDecay);
    } else {
        bool flatExtrapolation = true;
        return ext::make_shared<BlackVarianceSurfaceMoneynessForward>(ctx.cal, spot, ctx.expiryTimes, moneynessLevels,
            quotes, ctx.dc, ctx.ssmDividendTsh, ctx.ssmForecastTsh, stickyStrike, flatExtrapolation);
    }
}

ext::shared_ptr<BlackVolTermStructure> ScenarioSimMarket::createEquityVolStdDevs(const EquityVolBuildContext& ctx,
    RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten) {

    // Standard deviation levels.
    const auto& stdDevLevels = parameters_->equityVolStandardDevs(name);
    Size nExpiries = ctx.expiryTimes.size();
    Size nStrikes = stdDevLevels.size();

    // Create the forwards and the ATM volatilities for each expiry.
    vector<Real> forwards;
    forwards.reserve(nExpiries);
    vector<Real> atmVols;
    atmVols.reserve(nExpiries);
    for (const Date& exDate : ctx.expiryDates) {
        forwards.push_back(ctx.ssmEqIndexh->forecastFixing(exDate));
        atmVols.push_back(ctx.initEqvh->blackVol(exDate, forwards.back()));
    }

    // Need forward curve and ATM vol curve for the function call below.
    auto forwardCurve = Linear().interpolate(ctx.expiryTimes.begin(), ctx.expiryTimes.end(), forwards.begin());
    auto atmVolCurve = Linear().interpolate(ctx.expiryTimes.begin(), ctx.expiryTimes.end(), atmVols.begin());

    // Populate matrix of _absolute_ quotes.
    QuoteMatrix absQuotes(nStrikes, QuoteVec(nExpiries));
    BlackVarianceSurfaceStdDevs::populateVolMatrix(ctx.initEqvh, absQuotes, ctx.expiryTimes,
        stdDevLevels, forwardCurve, atmVolCurve);

    // Populate matrix of SSM quotes.
    QuoteMatrix quotes = absQuotes;
    if (useSpreadedTermStructures_) {
        for (Size i = 0; i < nStrikes; ++i)
            for (Size j = 0; j < nExpiries; ++j)
                quotes[i][j] = Handle<Quote>(ext::make_shared<SimpleQuote>(0.0));
    }

    // Store the simulation data, i.e., equity volatility quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;
    for (Size j = 0; j < nExpiries; ++j) {
        for (Size i = 0; i < nStrikes; ++i) {
            Size idx = i * nExpiries + j;
            RiskFactorKey riskFactorKey(rfKeyType, name, idx);
            simDataTmp.try_emplace(riskFactorKey, ext::dynamic_pointer_cast<SimpleQuote>(*quotes[i][j]));
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, absQuotes[i][j]->value());
        }
    }

    // Write the simulation data for the equity volatility std dev surface to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { stdDevLevels, ctx.expiryTimes });
    simDataWritten = true;

    // Create the equity volatility standard deviations surface.
    const Handle<Quote>& spot = ctx.ssmEqIndexh->equitySpot();
    bool stickyStrike = ctx.stickyness == Stickyness::StickyStrike;
    if (useSpreadedTermStructures_) {
        // A new spot quote i.e. does not update as SSM's spot quote updates.
        Handle<Quote> newSpot(ext::make_shared<SimpleQuote>(spot->value()));
        auto eqvDecay = parseDecayMode(parameters_->equityVolDecayMode());
        return ext::make_shared<SpreadedBlackVolatilitySurfaceStdDevs>(ctx.initEqvh, spot, ctx.expiryTimes,
            stdDevLevels, quotes, newSpot, ctx.initDividendTsh, ctx.initForecastTsh, ctx.ssmDividendTsh,
            ctx.ssmForecastTsh, stickyStrike, eqvDecay);
    } else {
        bool flatExtrapolation = true;
        return ext::make_shared<BlackVarianceSurfaceStdDevs>(ctx.cal, spot, ctx.expiryTimes, stdDevLevels, quotes,
            ctx.dc, *ctx.ssmEqIndexh, stickyStrike, flatExtrapolation);
    }
}

ext::shared_ptr<BlackVolTermStructure> ScenarioSimMarket::createEquityVolCurve(const EquityVolBuildContext& ctx,
    RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten) {

    // Containers to store the simulation data, i.e., equity volatility quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Quote vector to be populated below.
    QuoteVec quotes;
    quotes.reserve(ctx.expiryTimes.size());

    for (Size j = 0; j < ctx.expiryTimes.size(); j++) {
        const Date& expiryDate = ctx.expiryDates[j];
        Real forward = ctx.ssmEqIndexh->forecastFixing(expiryDate);
        Volatility vol = ctx.initEqvh->blackVol(expiryDate, forward);
        auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
        quotes.emplace_back(q);
        RiskFactorKey riskFactorKey(rfKeyType, name, j);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, vol);
    }

    // Write the simulation data for the equity volatility curve to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { ctx.expiryTimes });
    simDataWritten = true;

    // Create the equity volatility curve.
    if (useSpreadedTermStructures_) {
        // If simulate atm only is false, we use the ATM slice from the initial equity vol surface only.
        // The smile dynamics is sticky strike here always, assuming t0 is a surface.
        auto eqvDecay = parseDecayMode(parameters_->equityVolDecayMode());
        bool useAtmReferenceVolsOnly = !parameters_->simulateEquityVolATMOnly();
        return ext::make_shared<SpreadedBlackVolatilityCurve>(ctx.initEqvh, ctx.expiryTimes, quotes,
            useAtmReferenceVolsOnly, eqvDecay);
    } else {
        bool requireMonotoneVariance = false;
        auto atmCurve = ext::make_shared<BlackVarianceCurve3>(0, NullCalendar(), ctx.initEqvh->businessDayConvention(),
            ctx.dc, ctx.expiryTimes, quotes, requireMonotoneVariance);
        if (parameters_->simulateEquityVolATMOnly()) {
            // if we have a surface but are only simulating atm vols we wrap the atm curve and the full t0 surface
            Handle<BlackVolTermStructure> atmCurveHandle(atmCurve);
            return ext::make_shared<BlackVolatilityConstantSpread>(atmCurveHandle, ctx.initEqvh);
        } else {
            return atmCurve;
        }
    }
}

ext::shared_ptr<BlackVolTermStructure> ScenarioSimMarket::createCommodityVolMoneyness(const CommVolBuildContext& ctx,
    RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten) {

    // Be clear about what commodity volatility smile dynamics are supported.
    // Used in the volatility structure creation at the end of this method.
    const string& smileDynamics = parameters_->commodityVolSmileDynamics(name);
    auto stickyness = parseStickyness(smileDynamics);
    QL_REQUIRE(stickyness == Stickyness::StickyStrike || stickyness == Stickyness::StickyMoneyness,
        "ScenarioSimMarket: smile dynamics should be StickyStrike or StickyMoneyness for " << name
        << " but got " << smileDynamics);
    bool stickyStrike = stickyness == Stickyness::StickyStrike;

    // We will build a forward surface below which requires two yield term structures, one for the commodity price 
    // currency and another that recovers the commodity forward prices. We don't want the commodity prices changing 
    // with changes in the commodity price currency yield curve so we take a copy here on expiry pillars.

    // Firstly, copy of the SSM discount curve on expiry pillars for the commodity price currency.
    const string& commCcy = ctx.ssmPts->currency().code();
    auto ssmDisc = discountCurve(commCcy, ctx.configuration);
    Size nDiscTenors = ctx.expiryDates.front() == asof_ ? ctx.expiryDates.size() : ctx.expiryDates.size() + 1;
    vector<Date> discDates;
    discDates.reserve(nDiscTenors);
    vector<Real> discDfs;
    discDfs.reserve(nDiscTenors);
    discDates.push_back(asof_);
    discDfs.push_back(1.0);
    for (const auto& expiryDate : ctx.expiryDates) {
        if (expiryDate == asof_)
            continue;
        discDates.push_back(expiryDate);
        discDfs.push_back(ssmDisc->discount(expiryDate, true));
    }
    auto ssmDiscCopy = ext::make_shared<DiscountCurve>(discDates, discDfs, ssmDisc->dayCounter());
    Handle<YieldTermStructure> ssmDiscCopyh(ssmDiscCopy);
    ssmDiscCopyh->enableExtrapolation();

    // Yield term structure that recovers commodity prices.
    Handle<YieldTermStructure> ssmPriceYtsh(ext::make_shared<PriceTermStructureAdapter>(ctx.ssmPts, ssmDiscCopy));
    ssmPriceYtsh->enableExtrapolation();

    // Containers to store the simulation data, i.e., commodity volatility quote and value for each strike and tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Create surface of quotes, rows are moneyness, columns are expiries.
    QuoteMatrix quotes(ctx.moneynessLevels.size(), QuoteVec(ctx.expiryDates.size()));

    // Populate the quotes and the SSM containers.
    Size idx = 0;
    for (Size i = 0; i < ctx.moneynessLevels.size(); ++i) {
        for (Size j = 0; j < ctx.expiryDates.size(); ++j) {
            Real strike = ctx.moneynessLevels[i] * ctx.forwards[j];
            auto vol = ctx.initCommVolh->blackVol(ctx.expiryDates[j], strike);
            auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
            quotes[i][j] = Handle<Quote>(q);
            RiskFactorKey riskFactorKey(rfKeyType, name, idx);
            simDataTmp.try_emplace(riskFactorKey, q);
            if (useSpreadedTermStructures_)
                absoluteSimDataTmp.try_emplace(riskFactorKey, vol);
            ++idx;
        }
    }

    // Write the simulation data for the commodity volatility curve to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { ctx.moneynessLevels, ctx.expiryTimes });
    simDataWritten = true;

    // Create the commodity volatility structure.
    bool flatExtrapMoneyness = true;
    Handle<Quote> spot(QuantLib::ext::make_shared<DerivedPriceQuote>(Handle<PriceTermStructure>(ctx.ssmPts)));
    if (useSpreadedTermStructures_) {
        // Get init market curves to populate sticky ts in vol surface ctor
        auto initYts = ctx.initMarket->discountCurve(commCcy, ctx.configuration);
        Handle<YieldTermStructure> initPriceYtsh(ext::make_shared<PriceTermStructureAdapter>(ctx.initPts, *initYts));
        initPriceYtsh->enableExtrapolation();
        // A new spot quote i.e. does not update as SSM's spot quote updates.
        Handle<Quote> newSpot(ext::make_shared<SimpleQuote>(spot->value()));
        return ext::make_shared<SpreadedBlackVolatilitySurfaceMoneynessForward>(ctx.initCommVolh, spot, ctx.expiryTimes,
            ctx.moneynessLevels, quotes, newSpot, initPriceYtsh, initYts, ssmPriceYtsh, ssmDiscCopyh, stickyStrike);
    } else {
        return ext::make_shared<BlackVarianceSurfaceMoneynessForward>(ctx.initCommVolh->calendar(), spot,
            ctx.expiryTimes, ctx.moneynessLevels, quotes, ctx.dc, ssmPriceYtsh, ssmDiscCopyh, stickyStrike,
            flatExtrapMoneyness, BlackVolTimeExtrapolation::FlatVolatility, ctx.initCommVolh->volType(),
            ctx.initCommVolh->shift());
    }
}

ext::shared_ptr<BlackVolTermStructure> ScenarioSimMarket::createCommodityVolCurve(const CommVolBuildContext& ctx,
    RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten) {

    // For curve, we should have 1 moneyness level. It should be 1.0 but we don't enforce this.
    QL_REQUIRE(ctx.moneynessLevels.size() == 1, "ScenarioSimMarket: expected only 1 moneyness for " << name);
    Real moneyness = ctx.moneynessLevels.front();

    // Containers to store the simulation data, i.e., commodity volatility quote and value for each tenor.
    map<RiskFactorKey, ext::shared_ptr<SimpleQuote>> simDataTmp;
    map<RiskFactorKey, Real> absoluteSimDataTmp;

    // Quote vector to be populated below.
    QuoteVec quotes;
    quotes.reserve(ctx.expiryTimes.size());

    for (Size j = 0; j < ctx.expiryDates.size(); ++j) {
        Real strike = moneyness * ctx.forwards[j];
        auto vol = ctx.initCommVolh->blackVol(ctx.expiryDates[j], strike);
        auto q = ext::make_shared<SimpleQuote>(useSpreadedTermStructures_ ? 0.0 : vol);
        quotes.emplace_back(q);
        RiskFactorKey riskFactorKey(rfKeyType, name, j);
        simDataTmp.try_emplace(riskFactorKey, q);
        if (useSpreadedTermStructures_)
            absoluteSimDataTmp.try_emplace(riskFactorKey, vol);
    }

    // Write the simulation data for the commodity volatility curve to the SSM containers.
    writeSimData(simDataTmp, absoluteSimDataTmp, rfKeyType, name, { ctx.expiryTimes });
    simDataWritten = true;

    // Create the commodity volatility curve.
    if (useSpreadedTermStructures_) {
        // If simulate atm only is false, we use the ATM slice from the initial commodity vol surface only.
        auto decay = parseDecayMode(parameters_->commodityVolDecayMode());
        bool useAtmReferenceVolsOnly = !parameters_->simulateCommodityVolATMOnly();
        return ext::make_shared<SpreadedBlackVolatilityCurve>(ctx.initCommVolh, ctx.expiryTimes, quotes,
            useAtmReferenceVolsOnly, decay);
    } else {
        bool monotoneVar = false;
        return ext::make_shared<BlackVarianceCurve3>(0, NullCalendar(), ctx.initCommVolh->businessDayConvention(),
            ctx.dc, ctx.expiryTimes, quotes, monotoneVar, ctx.initCommVolh->volType(), ctx.initCommVolh->shift());
    }
}

const vector<vector<Real>>& ScenarioSimMarket::findCoordinates(RiskFactorKey::KeyType rfKeyType,
    const string& rfName) const {

    // Find the CoordinateData in the set that is not less than our search element.
    auto it = coordinatesData_.lower_bound(CoordinateData{ rfKeyType, rfName, {} });

    // Check that we have a match on the key type and name that we are looking for.
    QL_REQUIRE(it != coordinatesData_.end() && std::get<0>(*it) == rfKeyType && std::get<1>(*it) == rfName,
        "ScenarioSimMarket: coordinates not found for risk factor (" << rfKeyType << ", " << rfName << ")");

    // Check that we don't have duplicates for the same key type and name.
    auto itNext = std::next(it);
    QL_REQUIRE(itNext == coordinatesData_.end() || std::get<0>(*itNext) != rfKeyType || std::get<1>(*itNext) != rfName,
        "ScenarioSimMarket: duplicate coordinates found for risk factor (" << rfKeyType << ", " << rfName << ")");

    return std::get<2>(*it);
}

const vector<Real>& ScenarioSimMarket::find1DCoordinates(RiskFactorKey::KeyType rfKeyType, const string& rfName) const {

    const auto& coordinates = findCoordinates(rfKeyType, rfName);
    QL_REQUIRE(coordinates.size() == 1, "ScenarioSimMarket: find1DCoordinates expected a 1-D set of coordinates "
        " for risk factor (" << rfKeyType << ", " << rfName << ")");

    return coordinates.front();
}

Handle<YieldTermStructure> ScenarioSimMarket::copyYieldCurve(const string& curveId, RiskFactorKey::KeyType rfKeyType,
    const Handle<YieldTermStructure>& initMktYts, const Calendar& calendar) const {

    // Get the stored coordinates, i.e. set of pillar times, for the yield curve.
    const auto& coordinates = find1DCoordinates(rfKeyType, curveId);

    // Elements used to create discount factor curve via makeYieldCurve below.
    // Note: SSM coordinates and quotes omit the time zero pillar.
    auto nYtsNodes = coordinates.size() + 1;
    DayCounter dc = initMktYts->dayCounter();
    Calendar cal = calendar.empty() ? TARGET() : calendar;
    vector<Time> times;
    QuoteVec quotes;
    times.reserve(nYtsNodes);
    quotes.reserve(nYtsNodes);
    times.push_back(0.0);
    quotes.emplace_back(ext::make_shared<SimpleQuote>(1.0));

    for (Size i = 0; i < nYtsNodes - 1; ++i) {
        times.push_back(coordinates[i]);
        RiskFactorKey rfKey{rfKeyType, curveId, i};
        // simData_ gives the quotes that I want, i.e. 1 when useSpreadedTermStructures_ is true, and the actual 
        // discount factor when useSpreadedTermStructures_ false. Can only see a use for this method in the latter 
        // case but we cover both cases.
        auto it = simData_.find(rfKey);
        QL_REQUIRE(it != simData_.end(), "ScenarioSimMarket::copyYieldCurve: could not find discount "
            "factor for risk factor " << rfKey << " in the stored quotes.");
        Real df = it->second->value();
        quotes.emplace_back(ext::make_shared<SimpleQuote>(df));
    }

    // Make a copy of the yield curve.
    auto ycrd = parseYieldCurveRollDown(parameters_->yieldCurveRollDown());
    ext::shared_ptr<YieldTermStructure> yts = makeYieldCurve(curveId, useSpreadedTermStructures_, initMktYts, times,
        quotes, dc, calendar, parameters_->interpolation(), parameters_->extrapolation(), ycrd);

    if (initMktYts->allowsExtrapolation())
        yts->enableExtrapolation();

    return Handle<YieldTermStructure>(yts);
}

void ScenarioSimMarket::applyOffsetScenario() {
    // If we don't have an offset scenario, return.
    if (!offsetScenario_)
        return;

    // Check that we can recast the offset scenario.
    auto recastedScenario = recastScenario(offsetScenario_, offsetScenario_->coordinates(), coordinatesData_);
    QL_REQUIRE(recastedScenario, "ScenarioSimMarket: offset scenario couldn't be recast.");

    // Helper lambda to factor out the structure in the 4 cases below.
    auto updateSimData = [this, &recastedScenario](auto&& update) {
        for (auto& [key, quote] : simData_) {
            if (!recastedScenario->has(key)) {
                QL_FAIL("ScenarioSimMarket: offset scenario doesnt contain key " << key
                    << ". Internal error, possibly an internal error in the recastScenario method, contact dev.");
            }
            update(key, quote);
        }
    };

    // Deal with the 4 cases of absolute/relative and spreaded/non-spreaded term structures.
    bool isAbsolute = offsetScenario_->isAbsolute();
    if (isAbsolute && !useSpreadedTermStructures_) {
        updateSimData([&recastedScenario](const auto& key, const auto& quote) {
            quote->setValue(recastedScenario->get(key));
        });
    } else if (isAbsolute && useSpreadedTermStructures_) {
        updateSimData([this, &recastedScenario](const auto& key, const auto& quote) {
            auto recastedValue = recastedScenario->get(key);
            auto shift = getDifferenceScenario(key.keytype, absoluteSimData_[key], recastedValue);
            quote->setValue(shift);
            absoluteSimData_[key] = recastedValue;
        });
    } else if (!isAbsolute && !useSpreadedTermStructures_) {
        updateSimData([&recastedScenario](const auto& key, const auto& quote) {
            quote->setValue(addDifferenceToScenario(key.keytype, quote->value(), recastedScenario->get(key)));
        });
    } else if (!isAbsolute && useSpreadedTermStructures_) {
        updateSimData([this, &recastedScenario](const auto& key, const auto& quote) {
            auto recastedValue = recastedScenario->get(key);
            quote->setValue(recastedValue);
            absoluteSimData_[key] = addDifferenceToScenario(key.keytype, absoluteSimData_[key], recastedValue);
        });
    }
}

void ScenarioSimMarket::buildBaseScenario(const ext::shared_ptr<Market>& initMarket) {

    LOG("ScenarioSimMarket: start building base scenario.");

    // Need tmp and tmpAbs here because baseScenario_ and baseScenarioAbsolute_ are shared_ptr<Scenario> and so do 
    // not have the setCoordinates method that is used below.
    const Date asof = initMarket->asofDate();
    auto tmp = ext::make_shared<SimpleScenario>(asof, "BASE", 1.0);
    for (const auto& [rfKey, quote] : simData_) {
        tmp->add(rfKey, quote->value());
    }

    if (!useSpreadedTermStructures_) {
        tmp->setAbsolute(true);
        for (const auto& [type, name, coordinates] : coordinatesData_) {
            tmp->setCoordinates(type, name, coordinates);
        }
        baseScenarioAbsolute_ = baseScenario_ = tmp;
    } else {
        auto tmpAbs = ext::make_shared<SimpleScenario>(asof, "BASE", 1.0);
        for (const auto& [rfKey, value] : absoluteSimData_) {
            tmpAbs->add(rfKey, value);
        }
        tmp->setAbsolute(false);
        tmpAbs->setAbsolute(true);
        for (const auto& [type, name, coordinates] : coordinatesData_) {
            tmp->setCoordinates(type, name, coordinates);
            tmpAbs->setCoordinates(type, name, coordinates);
        }
        baseScenario_ = tmp;
        baseScenarioAbsolute_ = tmpAbs;
    }

    LOG("ScenarioSimMarket: finished building base scenario.");
}

} // namespace analytics
} // namespace ore

