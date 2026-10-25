/*
 Copyright (C) 2026 AcadiaSoft Inc.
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

#include <orea/engine/parmarket.hpp>
#include <orea/scenario/sensitivityscenariodata.hpp>
#include <orea/scenario/stressscenariodata.hpp>
#include <ored/configuration/curveconfigurations.hpp>
#include <ored/configuration/yieldcurveconfig.hpp>
#include <ored/marketdata/curvespecparser.hpp>
#include <ored/marketdata/inmemoryloader.hpp>
#include <ored/marketdata/todaysmarket.hpp>
#include <ored/marketdata/yieldcurve.hpp>
#include <ored/utilities/conventionparsers.hpp>
#include <ored/utilities/currencyparser.hpp>
#include <ored/utilities/marketdata.hpp>
#include <qle/quotes/derivedquote.hpp>
#include <qle/termstructures/averageoisratehelper.hpp>
#include <qle/termstructures/basistwoswaphelper.hpp>
#include <qle/termstructures/brlcdiratehelper.hpp>
#include <qle/termstructures/crossccybasismtmresetswaphelper.hpp>
#include <qle/termstructures/crossccybasisswaphelper.hpp>
#include <qle/termstructures/crossccyfixfloatmtmresetswaphelper.hpp>
#include <qle/termstructures/crossccyfixfloatswaphelper.hpp>
#include <qle/termstructures/oisratehelper.hpp>
#include <qle/termstructures/subperiodsswaphelper.hpp>
#include <qle/termstructures/tenorbasisswaphelper.hpp>

#include <boost/graph/adjacency_list.hpp>
#include <boost/graph/strong_components.hpp>
#include <boost/graph/topological_sort.hpp>

#include <algorithm>

namespace ore {
namespace analytics {

using namespace ore::data;
using namespace QuantExt;
using namespace QuantLib;

using std::set;
using std::string;

using RFKT = RiskFactorKey::KeyType;

namespace {

/*
 * Internal helper code to determine build order of a set of curve spec names. It is very similar to the dependency 
 * cycle code in TodaysMarket.
 * 
 * The keys in `dependencies` are the curve spec names that we need to build.
 * For each key in `dependencies`, the value is the set of curve spec names on which the key depends.
 * 
 * The set `alreadyBuilt` gives a set of curve spec names that are already built.
 *   - obviously, no element of this set will appear as a key in the `dependencies`.
 *   - some elements of this set can appear in the sets that are the values in `dependencies`.
 */
using BuildGroup = set<string>;
using BuildOrder = vector<BuildGroup>;
BuildOrder deriveBuildOrder(const map<string, set<string>>& dependencies, const set<string>& alreadyBuilt)
{
    using Graph = boost::adjacency_list<boost::setS, boost::vecS, boost::directedS>;
    using Vertex = boost::graph_traits<Graph>::vertex_descriptor;

    // Graph
    Graph graph;
    // Mapping from spec name to graph Vertex where here a graph Vertex is just an integer, i.e. a `std::size_t`.
    // So, for example: { {"Yield/USD/USD-SOFR", 0}, {"Yield/EUR/EUR-EURIBOR-3M", 1}, ... }
    map<string, Vertex> specNameToVertex;
    // Mapping from Vertex to spec name. The index position is the Vertex and the element at that position is the 
    // spec name associated with that Vertex in the graph.
    vector<string> vertexToSpecName(dependencies.size());

    // Create one graph Vertex for every yield curve that still needs to be built.
    for (const auto& [specName, _] : dependencies) {
        Vertex v = boost::add_vertex(graph);
        specNameToVertex.emplace(specName, v);
        vertexToSpecName[v] = specName;
    }

    // Add graph edges. If spec_a depends on spec_b, we create an edge from spec_b to spec_a i.e. spec_b ---> spec_a.
    // The topological ordering will therefore naturally place spec_b before spec_a.
    for (const auto& [specName, requiredSpecNames] : dependencies) {
        Vertex specVertex = specNameToVertex.at(specName);

        for (const auto& requiredSpecName : requiredSpecNames) {
            // Rule oout self-cycles early.
            QL_REQUIRE(requiredSpecName != specName, "ParMarket: curve spec " << specName << " depends on itself!");

            // This dependency has already been satisfied.
            if (alreadyBuilt.contains(requiredSpecName))
                continue;

            // Otherwise we must build it in ParMarket and expect to find a Vertex for it.
            auto requiredSpecIt = specNameToVertex.find(requiredSpecName);
            QL_REQUIRE(requiredSpecIt != specNameToVertex.end(), "ParMarket: while trying to order curves for "
                "building, failed to find " << requiredSpecName << " in elements to be built for " << specName);
            boost::add_edge(requiredSpecIt->second, specVertex, graph);
        }
    }

    // Find strongly connected components (SCCs). For our use case, we are grouping curve spec names into sets where 
    // any dependency cycles are collapsed into a single group. In most cases in practice, each curve spec name will be 
    // in its own group but we may end up with a group that contains more than one curve spec name e.g. in the past 
    // "Yield/AUD/AUD-BBSW-3M" and "Yield/AUD/AUD-BBSW-6M" was a cyclic group.
    //
    // To explain the code below more clearly, consider a generic example. Suppose graph is { (0, A), (1, B), (2, C),
    // (3, D), (4, E) } and B ---> A, C ---> B, A ---> C, C ---> D and E has no dependencies. So, from any of A, B or C 
    // you can follow arrows and get back to any of the others. D depends on C but you cannot go back to D so D is on 
    // its own. Also, E has no dependencies so it is on its own. So, you end up with three "components" or "SCC"s:
    // component 0 = { A, B, C }
    // component 1 = { D }
    // component 2 = { E }
    //
    // So, the following code for the generic example above would produce something like this:
    // vertex spec component
    //   0     A      0
    //   1     B      0
    //   2     C      0
    //   3     D      1
    //   4     E      2
    // i.e. the `component` vector of integers equal to { 0, 0, 0, 1, 2 } and a `componentCount` of 3.
    vector<int> component(boost::num_vertices(graph));
    int componentCount = boost::strong_components(graph, boost::make_iterator_property_map(
        component.begin(), boost::get(boost::vertex_index, graph)));

    // Create the build groups.
    vector<BuildGroup> groups(componentCount);
    for (Vertex v = 0; v < boost::num_vertices(graph); ++v) {
        groups[component[v]].insert(vertexToSpecName[v]);
    }

    // Build the condensation graph. Each SCC is collapsed into a single node. The condensation graph is always 
    // acyclic, so it can safely be topologically sorted. Note that `boost::setS` has been used as the first template 
    // when we defined `Graph` above. Therefore, a set is used to store outgoing edges from a vertex. Consequently, we 
    // can repeatedly add the same edge in the code below and it still represents just one edge. Mention this because 
    // here a (sourceComponent, targetComponent) pair can appear on multiple iterations of the loop below.
    Graph componentGraph(componentCount);

    for (auto [edgeIt, edgeEnd] = boost::edges(graph); edgeIt != edgeEnd; ++edgeIt) {
        Vertex source = boost::source(*edgeIt, graph);
        Vertex target = boost::target(*edgeIt, graph);
        int sourceComponent = component[source];
        int targetComponent = component[target];
        // Ignore edges internal to an SCC. Those dependencies are represented by the SCC itself.
        if (sourceComponent != targetComponent) {
            boost::add_edge(sourceComponent, targetComponent, componentGraph);
        }
    }

    // Topologically sort the condensation graph. boost::topological_sort writes vertices in reverse topological order.
    vector<int> reverseOrder;
    boost::topological_sort(componentGraph, std::back_inserter(reverseOrder));
    std::reverse(reverseOrder.begin(), reverseOrder.end());

    // Produce the final build order: a vector, giving the order, of sets of curve spec names that need to be built 
    // together. As mentioned above, the sets will generally have only one element but it is not necessary. For 
    // example, we could end up with something like:
    // {
    //   {"Yield/USD/USD-SOFR"},
    //   {"Yield/AUD/AUD-AONIA"},
    //   {"Yield/AUD/AUD-BBSW-3M", "Yield/AUD/AUD-BBSW-6M"},
    //   {"Yield/AUD/AUD-IN-USD"},
    //   ...
    // }
    BuildOrder result;
    result.reserve(reverseOrder.size());
    for (int componentId : reverseOrder) {
        result.push_back(groups[componentId]);
    }

    return result;
}

// Small helper that returns true if a risk factor key type is for a yield curve.
bool isYieldType(const RiskFactorKey::KeyType& rfKeyType) {
    using RFKT = RiskFactorKey::KeyType;

    switch (rfKeyType) {
    case RFKT::DiscountCurve:
    case RFKT::YieldCurve:
    case RFKT::IndexCurve:
    case RFKT::DividendYield:
        return true;
    default:
        return false;
    }
};

// Internal helper class that can be passed in to the `YieldCurve` constructor.
class ParMarketHelper : public MarketImpl {
public:
    ParMarketHelper() : MarketImpl(true) {}

    void addYieldCurve(const YieldCurveType& type, const string& ycKey, Handle<YieldTermStructure> ytsh,
        const string& configuration = Market::defaultConfiguration) const {
        yieldCurves_.try_emplace({configuration, type, ycKey}, std::move(ytsh));
    }
};

// Build a modified loader with the same quotes as `loader` except that for each market datum in `marketDatums`, 
// replace it with its clone.
ext::shared_ptr<InMemoryLoader> buildModifiedLoader(const Date& asof, const InMemoryLoader& loader,
    const set<ext::shared_ptr<MarketDatum>, SharedPtrMarketDatumComparator>& marketDatumsToClone) {

    auto modifiedLoader = ext::make_shared<InMemoryLoader>();

    for (const auto& md : loader.loadQuotes(asof)) {
        if (marketDatumsToClone.contains(md)) {
            modifiedLoader->add(md->clone());
        } else {
            modifiedLoader->add(md);
        }
    }

    return modifiedLoader;
}

// Shared logic to update the `curveKeyToLinkedCurveKeys` map.
void updateLinkedCurves(RFKT rfType, const string& rfName, const set<LinkedCurveId>& linkedCurves,
    map<ParMarket::CurveKey, set<ParMarket::CurveKey>>& curveKeyToLinkedCurveKeys) {

    if (linkedCurves.empty())
        return;

    using CurveKey = ParMarket::CurveKey;
    CurveKey curveKey{ rfType, rfName };
    for (const auto& [linkedCurveTypeStr, linkedCurveId] : linkedCurves) {
        RFKT linkedCurveType = parseRiskFactorKeyType(linkedCurveTypeStr);
        curveKeyToLinkedCurveKeys[curveKey].insert(CurveKey{ linkedCurveType, linkedCurveId });
    }
}

} // namespace

ParMarket::ParMarket(ext::shared_ptr<TodaysMarket> baseMarket, ext::shared_ptr<CurveConfigurations> curveConfigs,
    const set<CurveSetupKey>& curveSetupKeys, const map<CurveKey, set<CurveKey>>& curveKeyToLinkedCurveKeys)
    : baseMarket_(std::move(baseMarket)), curveConfigs_(std::move(curveConfigs)),
      loader_(ext::make_shared<InMemoryLoader>()) {

    // Check that for all keys in `curveKeyToLinkedCurveKeys`, there is a corresponding key in `curveSetupKeys`.
    set<CurveKey> curveKeys;
    for (const auto& curveSetupKey : curveSetupKeys)
        curveKeys.insert(CurveKey{ curveSetupKey.type, curveSetupKey.name });

    for (const auto& [curveKey, linkedCurveKeys] : curveKeyToLinkedCurveKeys) {
        QL_REQUIRE(curveKeys.contains(curveKey), "The curve key " << curveKey << " is not present in the curve set "
            "up keys but it is a parent key for a number of linked keys " << to_string(linkedCurveKeys));
    }

    init(curveSetupKeys, curveKeyToLinkedCurveKeys);
}

ParMarket::ParMarket(ext::shared_ptr<TodaysMarket> baseMarket, ext::shared_ptr<CurveConfigurations> curveConfigs,
    const SensitivityScenarioData& sensiConfig)
    : baseMarket_(std::move(baseMarket)), curveConfigs_(std::move(curveConfigs)),
      loader_(ext::make_shared<InMemoryLoader>()) {

    QL_REQUIRE(sensiConfig.directPar(), "ParMarket: the sensitivity configuration needs at least one par curve.");

    using CSDPData = SensitivityScenarioData::CurveShiftDirectParData;

    // Result to be populated.
    set<CurveSetupKey> curveSetupKeys;
    map<CurveKey, set<CurveKey>> curveKeyToLinkedCurveKeys;

    // Lambda to populate `curveSetupKeys` for different risk factor key types.
    auto addDirectParCurveSetupKeys = [&curveSetupKeys, &curveKeyToLinkedCurveKeys](
        const auto& curveShiftData, RFKT type) {

        for (const auto& [name, csd] : curveShiftData) {
            if (auto parCsd = ext::dynamic_pointer_cast<CSDPData>(csd)) {
                QL_REQUIRE(!parCsd->curveId.empty(), "ParMarket: direct par data configured for (" << type << ", "
                    << name << ") but the curve ID is empty.");
                curveSetupKeys.insert(CurveSetupKey{ type, name, parCsd->curveId, parCsd->parCurveId });
                updateLinkedCurves(type, name, parCsd->linkedCurves, curveKeyToLinkedCurveKeys);
            }
        }
    };

    // Populate `curveSetupKeys` where any of the yield shift data has a direct par configured.
    addDirectParCurveSetupKeys(sensiConfig.discountCurveShiftData(), RFKT::DiscountCurve);
    addDirectParCurveSetupKeys(sensiConfig.indexCurveShiftData(), RFKT::IndexCurve);
    addDirectParCurveSetupKeys(sensiConfig.yieldCurveShiftData(), RFKT::YieldCurve);
    addDirectParCurveSetupKeys(sensiConfig.dividendYieldShiftData(), RFKT::DividendYield);

    init(curveSetupKeys, curveKeyToLinkedCurveKeys);
}

ParMarket::ParMarket(ext::shared_ptr<TodaysMarket> baseMarket, ext::shared_ptr<CurveConfigurations> curveConfigs,
    const StressTestScenarioData& stressConfig)
    : baseMarket_(std::move(baseMarket)), curveConfigs_(std::move(curveConfigs)),
      loader_(ext::make_shared<InMemoryLoader>()) {

    QL_REQUIRE(stressConfig.containsParCurves(), "ParMarket: stress test configuration needs at least one par curve.");

    // Result to be populated.
    set<CurveSetupKey> curveSetupKeys;
    map<CurveKey, set<CurveKey>> curveKeyToLinkedCurveKeys;

    // Lambda to populate `curveSetupKeys` for different risk factor key types.
    auto addDirectParCurveSetupKeys = [&curveSetupKeys, &curveKeyToLinkedCurveKeys](
        const auto& curveShiftData, RFKT type) {

        for (const auto& [name, shiftData] : curveShiftData) {
            if (shiftData->parData) {
                const auto& pd = shiftData->parData;
                curveSetupKeys.insert(CurveSetupKey{ type, name, pd->curveId, pd->parCurveId });
                updateLinkedCurves(type, name, shiftData->linkedCurves, curveKeyToLinkedCurveKeys);
            }
        }
    };

    // For each stress test case configured in stress testing configuration, add par curve keys.
    for (const auto& testCase : stressConfig.data()) {
        addDirectParCurveSetupKeys(testCase.discountCurveShifts, RFKT::DiscountCurve);
        addDirectParCurveSetupKeys(testCase.indexCurveShifts, RFKT::IndexCurve);
        addDirectParCurveSetupKeys(testCase.yieldCurveShifts, RFKT::YieldCurve);
    }

    init(curveSetupKeys, curveKeyToLinkedCurveKeys);
}

void ParMarket::init(const set<CurveSetupKey>& curveSetupKeys,
    const map<CurveKey, set<CurveKey>>& curveKeyToLinkedCurveKeys) {

    QL_REQUIRE(!curveSetupKeys.empty(), "ParMarket: curve setup keys should not be empty.");

    // Populate all linked curve keys. Check that a linked key does not point at multiple parents or itself.
    for (const auto& [parentKey, linkedKeys] : curveKeyToLinkedCurveKeys) {
        for (const auto& linkedKey : linkedKeys) {
            QL_REQUIRE(linkedKey != parentKey, "ParMarket: the linked key " << linkedKey << " is pointing at itself.");
            auto [it, inserted] = linkedCurveToParentCurve_.emplace(linkedKey, parentKey);
            QL_REQUIRE(inserted, "ParMarket: the linked key " << linkedKey << " with parent key " << parentKey
                << "already has another parent key. The configuration should be checked.");
        }
    }

    // Populate the set of requested keys.
    for (const auto& curveSetupKey : curveSetupKeys) {
        auto [it, inserted] = requestedKeys_.insert(CurveKey{ curveSetupKey.type, curveSetupKey.name });
        QL_REQUIRE(inserted, "ParMarket: the curve set-up key " << curveSetupKey << " is duplicated with a different "
            "'curveId'. The configuration should be checked.");
    }

    // Check that none of the linked curve keys appear in the top level requested keys.
    for (const auto& [linkedCurveKey, _] : linkedCurveToParentCurve_) {
        QL_REQUIRE(!requestedKeys_.contains(linkedCurveKey), "ParMarket: the linked curve key " << linkedCurveKey
            << " is also in the top level request keys. The configuration should be checked.");
    }

    // Populate map from currency code to fallback discount curve spec name for that currency.
    populateFallbackDiscountSpecs();

    // Iterate over configured curves for different risk factor types, generate par rates and populate loader_.
    generateCurveData(reorderCurveKeys(curveSetupKeys));

    // Build the requested yield curves using par rates that have been generated and added to loader_.
    buildYieldCurves();
}

ext::optional<ParMarket::YieldCurveDataResult> ParMarket::yieldCurveData(RiskFactorKey::KeyType type,
    const string& name) const {

    // If the risk factor key is not of yield type, log a warning and return nothing.
    if (!isYieldType(type)) {
        WLOG("ParMarket: yield curve data requested for risk factor type " << type << " and name " << name
            << " but the risk factor type does not map to a yield curve type.");
        return ext::nullopt;
    }

    CurveKey dataKey{ type, name };

    // Update `dataKey` to the parent key if it is a linked key.
    bool linked = false;
    if (auto it = linkedCurveToParentCurve_.find(dataKey); it != linkedCurveToParentCurve_.end()) {
        dataKey = it->second;
        linked = true;
    }

    // After the update, if `dataKey` is not in the top-level keys, we don't have it.
    if (!requestedKeys_.contains(dataKey))
        return ext::nullopt;

    // Return the yield curve data if it is found via the top-level key dataKey.
    if (auto it = yieldCurveData_.find(dataKey); it != yieldCurveData_.end()) {
        return YieldCurveDataResult{ std::cref(it->second), dataKey, linked };
    }

    WLOG("ParMarket: curve key " << dataKey << " was requested during construction but there is no yield curve data.");
    return ext::nullopt;
}

void ParMarket::populateFallbackDiscountSpecs() {

    // Populate the map `inCcySpecs` with "currency code" -> "discount yield curve spec name" for the configuration 
    // `inccy`. Populate `fallbackDiscountSpecs_` with the same mapping for the configuration `default`.
    map<string, string> inCcySpecs;
    for (const auto& [curveSpecName, marketObjKeys] : baseMarket_->curveLookup()) {
        for (const auto& marketObjKey : marketObjKeys) {

            if (marketObjKey.marketObject != MarketObject::DiscountCurve)
                continue;

            if (marketObjKey.configuration == Market::inCcyConfiguration) {
                auto [_, inserted] = inCcySpecs.try_emplace(marketObjKey.name, curveSpecName);
                QL_REQUIRE(inserted, "Duplicate '" << Market::inCcyConfiguration << "' discount curve mapping "
                    "for currency " << marketObjKey.name);
            } else if (marketObjKey.configuration == Market::defaultConfiguration) {
                auto [_, inserted] = fallbackDiscountSpecs_.try_emplace(marketObjKey.name, curveSpecName);
                QL_REQUIRE(inserted, "Duplicate '" << Market::defaultConfiguration << "' discount curve mapping "
                    "for currency " << marketObjKey.name);
            }

        }
    }

    // `inccy` mappings take precedence over `default` mappings.
    for (const auto& [ccy, discountCurveSpecName] : inCcySpecs) {
        fallbackDiscountSpecs_.insert_or_assign(ccy, discountCurveSpecName);
    }
}

vector<ParMarket::CurveSetupKey> ParMarket::reorderCurveKeys(const set<CurveSetupKey>& curveSetupKeys) const {

    // This will hold the result { [A], [B], [C] } where:
    // A = block of keys with yield curves without average OIS segments
    // B = block of keys with yield curves with average OIS segments (may be none)
    // C = all non yield curve keys
    vector<CurveSetupKey> sortedKeys;

    // Partition keys into yield keys and non-yield keys.
    auto isYieldTypeKey = [](const CurveSetupKey& csk) {
        return isYieldType(csk.type);
    };

    vector<CurveSetupKey> yieldKeys;
    vector<CurveSetupKey> nonYieldKeys;
    std::partition_copy(curveSetupKeys.begin(), curveSetupKeys.end(), std::back_inserter(yieldKeys),
        std::back_inserter(nonYieldKeys), isYieldTypeKey);

    // Now partition `yieldKeys`, putting those without average OIS segments directly into the result `sortedKeys` and 
    // those with average OIS segments into `avgOisYieldKeys`.
    auto isNonAverageOis = [this](const CurveSetupKey& key) {
        QL_REQUIRE(curveConfigs_->hasYieldCurveConfig(key.curveId), "ParMarket: curve configuration for "
            << key.curveId << " not found while processing curve setup key " << key);
        auto curveConfig = curveConfigs_->yieldCurveConfig(key.curveId);

        const auto& segments = curveConfig->curveSegments();
        return std::none_of(segments.begin(), segments.end(), [](const auto& segment) {
            return segment->type() == YieldCurveSegment::Type::AverageOIS; });
    };

    std::vector<CurveSetupKey> avgOisYieldKeys;
    std::partition_copy(yieldKeys.begin(), yieldKeys.end(), std::back_inserter(sortedKeys),
        std::back_inserter(avgOisYieldKeys), isNonAverageOis);

    // Add back the partitioned keys.
    sortedKeys.insert(sortedKeys.end(), avgOisYieldKeys.begin(), avgOisYieldKeys.end());
    sortedKeys.insert(sortedKeys.end(), nonYieldKeys.begin(), nonYieldKeys.end());

    return sortedKeys;
}

void ParMarket::generateCurveData(const vector<CurveSetupKey>& curveSetupKeys) {
    for (const auto& curveSetupKey : curveSetupKeys) {
        switch (curveSetupKey.type)
        {
        case RiskFactorKey::KeyType::DiscountCurve:
        case RiskFactorKey::KeyType::YieldCurve:
        case RiskFactorKey::KeyType::IndexCurve:
        case RiskFactorKey::KeyType::DividendYield:
            generateYieldCurveData(curveSetupKey);
            break;
        default:
            QL_FAIL("ParMarket: unsupported risk factor type " << curveSetupKey.type
                << " while processing curve setup key " << curveSetupKey);
        }
    }
}

void ParMarket::generateYieldCurveData(const CurveSetupKey& curveSetupKey) {

    // Get the par curve configuration.
    const string& parCurveId = curveSetupKey.parCurveId.empty() ? curveSetupKey.curveId : curveSetupKey.parCurveId;
    QL_REQUIRE(curveConfigs_->hasYieldCurveConfig(parCurveId), "ParMarket: curve configuration for "
        << parCurveId << " not found while processing curve setup key " << curveSetupKey);
    auto curveConfig = curveConfigs_->yieldCurveConfig(parCurveId);

    // Create the par yield curve spec.
    auto parYcSpec = ext::make_shared<YieldCurveSpec>(curveConfig->currency(), parCurveId);

    // Get the base market yield curve.
    auto baseYcSpec = ext::make_shared<YieldCurveSpec>(curveConfig->currency(), curveSetupKey.curveId);
    auto baseYtsh = baseMarket_->yieldCurveBySpecName(baseYcSpec->name());

    // Process the yield curve to generate par rates and add them to the loader_.
    processYieldCurve(curveConfig, baseYtsh, parYcSpec);

    // Update the mapping from curve spec name to curve keys.
    CurveKey curveKey{ curveSetupKey.type, curveSetupKey.name };
    specNameToCurveKeys_[parYcSpec->name()].insert(curveKey);
}

void ParMarket::buildYieldCurves() {

    if (yieldCurveDependencies_.empty())
        return;

    // After we have generated the curve data, we should have asked `baseMarket_` for all the dependent yield curves.
    // Now make our copy and remove the ones that we need to build if they are present.
    requiredYieldCurves_ = baseMarket_->requiredYieldCurves();
    for (const auto& [ycSpecName, _] : yieldCurveDependencies_)
        requiredYieldCurves_.erase(ycSpecName);

    // Store the yield curve spec names that are already built.
    set<string> alreadyBuilt;
    for (const auto& [specName, _] : requiredYieldCurves_)
        alreadyBuilt.insert(specName);

    // Create this helper to store the fallback discount curves to pass into the `YieldCurve` constructor.
    auto helperMarket = ext::make_shared<ParMarketHelper>();
    for (const auto& [ccy, ycSpecName] : fallbackDiscountSpecs_) {
        if (auto it = requiredYieldCurves_.find(ycSpecName); it != requiredYieldCurves_.end()) {
            helperMarket->addYieldCurve(YieldCurveType::Discount, ccy, it->second->handle(ycSpecName));
        }
    }

    // Get the ordered groups of yield curve spec names that need to be built.
    BuildOrder orderedYcSpecNameGroups = deriveBuildOrder(yieldCurveDependencies_, alreadyBuilt);

    // Variables needed in the loop below.
    Date asof = baseMarket_->asofDate();
    auto fxTriangulation = baseMarket_->fxTriangulation();
    bool preserveQuoteLinkage = true;
    bool buildCalibrationInfo = false;
    bool useAtParCoupons = true;
    bool bootstrapAlwaysInitial = true;
    auto iborFallbackConfig = baseMarket_->iborFallbackConfig();
    const map<string, ext::shared_ptr<DefaultCurve>> emptyDefaultCurves;
    const map<string, ext::shared_ptr<InflationCurve>> emptyInflationCurves;

    // One `YieldCurve` for each group of spec names. Recall, in most cases, the group will have one yield curve spec.
    for (const auto& ycSpecNameGroup : orderedYcSpecNameGroups) {

        // Create the vector of yield curve specs for the YieldCurve ctor.
        vector<ext::shared_ptr<YieldCurveSpec>> ycspecs;
        ycspecs.reserve(ycSpecNameGroup.size());
        for (const auto& ycSpecName : ycSpecNameGroup) {
            auto ycSpec = ext::dynamic_pointer_cast<YieldCurveSpec>(parseCurveSpec(ycSpecName));
            QL_REQUIRE(ycSpec, "ParMarket: failed to convert curve spec name " << ycSpecName << " to a YieldCurveSpec");
            ycspecs.push_back(ycSpec);
        }

        // Create the yield curve.
        auto yieldCurve = ext::make_shared<YieldCurve>(asof, ycspecs, *curveConfigs_, *loader_, requiredYieldCurves_,
            emptyDefaultCurves, emptyInflationCurves, *fxTriangulation, nullptr, iborFallbackConfig,
            preserveQuoteLinkage, buildCalibrationInfo, helperMarket.get(), useAtParCoupons, bootstrapAlwaysInitial);

        for (Size i = 0; i < ycspecs.size(); ++i) {

            const auto& ycSpecName = ycspecs[i]->name();

            // Is this yield curve spec name associated with more than one top-level curve keys. If so, we need to 
            // build a new yield term structure linked to new quotes for each.
            const auto& curveKeys = specNameToCurveKeys_.at(ycSpecName);
            QL_REQUIRE(!curveKeys.empty(), "ParMarket: no curve keys found for yield curve spec name " << ycSpecName);

            // Standard case is that there is one curve key for the yield curve spec.
            // However, need to cover the case where there are multiple.

            // Use the first curve key as the primary one and populate yieldCurveData_.
            auto it = curveKeys.begin();
            populateYieldCurveData(yieldCurve, ycSpecName, *it);

            // Create set of market datums that we need to clone in a modified loader (only if more than one key).
            set<ext::shared_ptr<MarketDatum>, SharedPtrMarketDatumComparator> marketDatumsToClone;
            if (curveKeys.size() > 1) {
                const auto& ycData = yieldCurveData_.at(*it);
                for (const auto& nodeInfo : ycData.nodeInfo) {
                    marketDatumsToClone.insert(nodeInfo.marketDatum);
                }
            }

            // Create a separate yield curve for the remaining curve keys (again, only if more than one key).
            for (++it; it != curveKeys.end(); ++it) {
                auto modifiedLoader = buildModifiedLoader(asof, *loader_, marketDatumsToClone);
                auto modifiedYieldCurve = ext::make_shared<YieldCurve>(asof, ycspecs, *curveConfigs_, *modifiedLoader,
                    requiredYieldCurves_, emptyDefaultCurves, emptyInflationCurves, *fxTriangulation, nullptr,
                    iborFallbackConfig, preserveQuoteLinkage, buildCalibrationInfo, helperMarket.get());
                populateYieldCurveData(modifiedYieldCurve, ycSpecName, *it);
            }

            // Update the `requiredYieldCurves_` map with the built `YieldCurve`.
            requiredYieldCurves_.try_emplace(ycSpecName, yieldCurve);

            // If this spec is the fallback discount curve for its currency, add it to the helper market so that it can
            // be used by subsequent yield curves that depend on it.
            if (auto it = fallbackDiscountSpecs_.find(ycspecs[i]->ccy()); it != fallbackDiscountSpecs_.end()) {
                if (it->second == ycSpecName) {
                    helperMarket->addYieldCurve(YieldCurveType::Discount, it->first, yieldCurve->handle(ycSpecName));
                }
            }

        }
    }
}

void ParMarket::populateYieldCurveData(const ext::shared_ptr<YieldCurve>& yieldCurve, const string& ycSpecName,
    const CurveKey& curveKey) {

    // Create the ParMarket yield curve node info from the YieldCurve node info.
    const auto& vYcNodeInfo = yieldCurve->nodeInfo(ycSpecName);
    vector<YieldCurveNodeInfo> nodeInfo;
    nodeInfo.reserve(vYcNodeInfo.size());
    for (const auto& ycNodeInfo : vYcNodeInfo)
        nodeInfo.emplace_back(ycNodeInfo.mainPillarTime, ycNodeInfo.marketDatum);

    // Add it to yieldCurveData_, for the given curve key.
    YieldCurveData ycd{
        yieldCurve->handle(ycSpecName),
        std::move(nodeInfo),
        yieldCurve->fxSpotInfo(ycSpecName),
        yieldCurve->flattenedHandle(ycSpecName)
    };
    yieldCurveData_.try_emplace(curveKey, std::move(ycd));
}

void ParMarket::processYieldCurve(const ext::shared_ptr<YieldCurveConfig>& curveConfig,
    const Handle<YieldTermStructure>& ytsh, const ext::shared_ptr<YieldCurveSpec>& ycSpec) {

    DLOG("ParMarket: start processing yield curve: " << ycSpec->name());

    const string& curveId = curveConfig->curveID();

    // Add the yield curve spec name of the yield curve we are processing as a key to the `yieldCurveDependencies_`.
    auto [_, inserted] = yieldCurveDependencies_.try_emplace(ycSpec->name());

    // If we have already processed this yield curve spec name, return early.
    if (!inserted)
        return;

    // If the curve is configured with an explicit discount curve, that is not itself, get a Handle to it.
    Handle<YieldTermStructure> discYtsh;
    bool discYtsGiven = false;
    const string& discCurveId = curveConfig->discountCurveID();
    if (!discCurveId.empty() && discCurveId != curveId) {
        discYtsh = getBaseMarketYts(discCurveId, curveConfig->currency(), ycSpec->name());
        discYtsGiven = true;
    }

    for (const auto& segment : curveConfig->curveSegments()) {
        switch (segment->type())
        {
        case YieldCurveSegment::Type::Deposit:
            processDeposits(curveId, segment, ytsh);
            break;
        case YieldCurveSegment::Type::FRA:
            processFras(curveId, segment, ytsh);
            break;
        case YieldCurveSegment::Type::Future:
            processFutures(curveId, segment, ytsh);
            break;
        case YieldCurveSegment::Type::OIS:
            processOiSwaps(curveConfig, segment, ytsh, discYtsh, discYtsGiven, ycSpec);
            break;
        case YieldCurveSegment::Type::AverageOIS:
            processAvgOiSwaps(curveConfig, segment, ytsh, discYtsh, discYtsGiven, ycSpec);
            break;
        case YieldCurveSegment::Type::Swap:
            processSwaps(curveConfig, segment, ytsh, discYtsh);
            break;
        case YieldCurveSegment::Type::TenorBasis:
            processTenorBasisSwaps(curveConfig, segment, ytsh, discYtsh, discYtsGiven, ycSpec);
            break;
        case YieldCurveSegment::Type::TenorBasisTwo:
            processTenorBasisTwoSwaps(curveConfig, segment, ytsh, discYtsh, discYtsGiven, ycSpec);
            break;
        case YieldCurveSegment::Type::BMABasis:
            processBmaSwaps(curveConfig, segment, ytsh, discYtsh, ycSpec);
            break;
        case YieldCurveSegment::Type::FXForward:
            processFxForwards(curveConfig, segment, ytsh, ycSpec);
            break;
        case YieldCurveSegment::Type::CrossCcyBasis:
            processCrossCcyBasisSwaps(curveConfig, segment, ytsh, ycSpec);
            break;
        case YieldCurveSegment::Type::CrossCcyFixFloat:
            processCrossCcyFixFloatSwaps(curveConfig, segment, ytsh, ycSpec);
            break;
        case YieldCurveSegment::Type::Discount:
        case YieldCurveSegment::Type::Zero:
        case YieldCurveSegment::Type::ZeroSpread:
        case YieldCurveSegment::Type::DiscountRatio:
        case YieldCurveSegment::Type::FittedBond:
        case YieldCurveSegment::Type::WeightedAverage:
        case YieldCurveSegment::Type::YieldPlusDefault:
        case YieldCurveSegment::Type::IborFallback:
        case YieldCurveSegment::Type::BondYieldShifted:
            QL_FAIL("ParMarket: unsupported yield curve segment type, " << segment->type()
                << ", while processing curve configuration " << curveConfig->curveID());
        default:
            QL_FAIL("ParMarket: unrecognised yield curve segment type (" << static_cast<int>(segment->type())
                << ") while processing curve configuration " << curveConfig->curveID());
        }
    }

    DLOG("ParMarket: finished processing yield curve: " << ycSpec->name());
}

void ParMarket::processDeposits(const string& curveId, const ext::shared_ptr<YieldCurveSegment>& segment,
    const Handle<YieldTermStructure>& ytsh) {

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto depositConvention = conventions->get<DepositConvention>(segment->conventionsID());

    // Get specific segment type.
    auto depositSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(depositSegment, "ParMarket: expected a 'SimpleYieldCurveSegment' while "
        "processing deposits for curve " << curveId);

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.01;
    auto pillarChoice = segment->pillarChoice();
    const auto& yts = *ytsh;

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto & [quoteId, _] : depositSegment->quotes()) {

        // Create a rate helper.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto mmq = ext::dynamic_pointer_cast<MoneyMarketQuote>(md);
        QL_REQUIRE(mmq, "ParMarket: quote '" << quoteId << "' is not a 'MoneyMarketQuote' while "
            "processing deposits for curve " << curveId);
        auto helper = createDepositHelper(mmq, depositConvention, pillarChoice);

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Real parRate = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        mmq->setValue(parRate);
        loader_->add(mmq);
    }
}

void ParMarket::processFras(const string& curveId, const ext::shared_ptr<YieldCurveSegment>& segment,
    const Handle<YieldTermStructure>& ytsh) {

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto fraConvention = conventions->get<FraConvention>(segment->conventionsID());

    // Get specific segment type.
    auto fraSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(fraSegment, "ParMarket: expected a 'SimpleYieldCurveSegment' while "
        "processing FRAs for curve " << curveId);

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.01;
    auto pillarChoice = segment->pillarChoice();
    const auto& yts = *ytsh;

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [quoteId, _] : fraSegment->quotes()) {

        // Create a rate helper.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto helper = createFraHelper(md, fraConvention, pillarChoice);

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Real parRate = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        md->setValue(parRate);
        loader_->add(md);
    }
}

void ParMarket::processFutures(const string& curveId, const ext::shared_ptr<YieldCurveSegment>& segment,
    const Handle<YieldTermStructure>& ytsh) {

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto futureConvention = conventions->get<FutureConvention>(segment->conventionsID());

    // Get specific segment type.
    auto futureSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(futureSegment, "ParMarket: expected a 'SimpleYieldCurveSegment' while "
        "processing futures for curve " << curveId);

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    auto pillarChoice = segment->pillarChoice();
    const auto& yts = *ytsh;
    bool inclConvexityAdj = futureSegment->includeConvexityAdjustment();

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [_, quote] : organiseFutureQuotes(getFutureQuotes(futureSegment))) {

        // Future market datum.
        const auto& futureMd = quote.price;
        if (!futureMd)
            continue;

        // If convexity adjustment is requested, get the convexity quote and also add it to ParMarket's loader.
        Handle<Quote> convexityQuote;
        if (inclConvexityAdj) {
            QL_REQUIRE(quote.convexityAdjustment, "ParMarket: missing convexity quote for " << futureMd->name());
            convexityQuote = quote.convexityAdjustment->quote();
            loader_->add(quote.convexityAdjustment->clone());
        }

        // Create a rate helper.
        ext::shared_ptr<RateHelper> helper;

        // Depending on the index in the conventions, we have an overnight indexed future or a money market future.
        if (auto onIndex = ext::dynamic_pointer_cast<OvernightIndex>(futureConvention->index())) {
            auto oiFutureQuote = ext::dynamic_pointer_cast<OIFutureQuote>(futureMd);
            QL_REQUIRE(oiFutureQuote, "ParMarket: the index in the future conventions " << segment->conventionsID()
                << " is an overnight index so expected an 'OIFutureQuote' while processing futures for " << curveId);
            helper = createOiFutureHelper(asof, oiFutureQuote, convexityQuote, futureConvention, onIndex,
                pillarChoice);
        } else {
            auto mmFutureQuote = ext::dynamic_pointer_cast<MMFutureQuote>(futureMd);
            QL_REQUIRE(mmFutureQuote, "ParMarket: the index in the future conventions " << segment->conventionsID()
                << " is not an overnight index so expected a 'MMFutureQuote' while processing futures for " << curveId);
            helper = createMmFutureHelper(asof, mmFutureQuote, convexityQuote, futureConvention, pillarChoice);
        }

        // Note helper may be null if date implied from future quote is not sensible relative to the `asof` date.
        if (!helper)
            continue;

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Real parRate = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        futureMd->setValue(parRate);
        loader_->add(futureMd);
    }
}

void ParMarket::processOiSwaps(const ext::shared_ptr<YieldCurveConfig>& curveConfig,
    const ext::shared_ptr<YieldCurveSegment>& segment, const Handle<YieldTermStructure>& ytsh,
    const Handle<YieldTermStructure>& discYtsh, bool discYtsGiven, const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    const string& curveId = curveConfig->curveID();
    const string& curveCcy = curveConfig->currency();

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto oisConvention = conventions->get<OisConvention>(segment->conventionsID());

    // Get specific segment type.
    auto oisSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(oisSegment, "ParMarket: expected a 'SimpleYieldCurveSegment' while "
        "processing overnight indexed swaps for curve " << curveId);

    // If the curve is configured with an explicit projection curve, that is not itself, link the ON index to it.
    auto [onIndex, onIndexTsGiven] = getIndexWithTs(oisConvention->index(), oisSegment->projectionCurveID(),
        curveCcy, parentYcs);

    // BRL CDI overnight needs a specialised rate helper so we use this below to switch.
    auto brlCdiIndex = ext::dynamic_pointer_cast<BRLCdi>(onIndex);

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.01;
    auto pillarChoice = segment->pillarChoice();
    const auto& yts = *ytsh;

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [quoteId, _] : oisSegment->quotes()) {

        // Parse the quote.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto swapQuote = ext::dynamic_pointer_cast<SwapQuote>(md);
        QL_REQUIRE(swapQuote, "ParMarket: quote '" << quoteId << "' is not a 'SwapQuote' while "
            "processing overnight indexed swaps for curve " << curveId);

        // The type of helper built depends on the index and the quote.
        ext::shared_ptr<RateHelper> helper;
        if (brlCdiIndex) {
            helper = createBrlCdiHelper(swapQuote, oisConvention, brlCdiIndex, onIndexTsGiven,
                discYtsh, discYtsGiven, pillarChoice);
        } else if (swapQuote->startDate() == Null<Date>() || swapQuote->maturityDate() == Null<Date>()) {
            helper = createOisHelper(swapQuote, oisConvention, onIndex, onIndexTsGiven,
                discYtsh, discYtsGiven, pillarChoice);
        } else {
            helper = createDatedOisHelper(swapQuote, oisConvention, onIndex, onIndexTsGiven,
                discYtsh, discYtsGiven, pillarChoice);
        }

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Real parRate = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        md->setValue(parRate);
        loader_->add(md);
    }
}

void ParMarket::processAvgOiSwaps(const ext::shared_ptr<YieldCurveConfig>& curveConfig,
    const ext::shared_ptr<YieldCurveSegment>& segment, const Handle<YieldTermStructure>& ytsh,
    const Handle<YieldTermStructure>& discYtsh, bool discYtsGiven, const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    const string& curveId = curveConfig->curveID();
    const string& curveCcy = curveConfig->currency();

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto avgOisConvention = conventions->get<AverageOisConvention>(segment->conventionsID());

    // Get specific segment type.
    auto avgOisSegment = ext::dynamic_pointer_cast<AverageOISYieldCurveSegment>(segment);
    QL_REQUIRE(avgOisSegment, "ParMarket: expected a 'AverageOISYieldCurveSegment' while "
        "processing average overnight indexed swaps for curve " << curveId);

    // Average OIS quote is a composite of a swap quote and a basis spread quote. Expect even number of quotes.
    const auto& quoteIds = avgOisSegment->quotes();
    QL_REQUIRE(quoteIds.size() % 2 == 0, "Expected an even number of quotes in average OIS segment but got "
        << quoteIds.size() << " for curve " << curveId);

    // If the curve is configured with an explicit projection curve, that is not itself, link the ON index to it.
    auto [onIndex, onIndexTsGiven] = getIndexWithTs(avgOisConvention->index(), avgOisSegment->projectionCurveID(),
        curveCcy, parentYcs);

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.0001;
    auto pillarChoice = segment->pillarChoice();
    const auto& yts = *ytsh;
    auto baseLoader = baseMarket_->loader();

    // We assume in the loop below, with checks, that `i` gives the swap rate and `i + 1` gives the spread. It is the 
    // spread quote that we will be adding to the loader here. We expect that the swap quote has already been 
    // configured in the curve configuration and added to this par market loader. If it hasn't the code below fails.
    // We leave the processing of yield curves with average OIS segments to last to allow for this.
    for (Size i = 0; i < quoteIds.size(); i += 2) {

        // Firstly, check the loader has the swap rate quote. We order average OISs last to allow the ParMarket to have 
        // generated a swap quote. If it is not there, we try the original loader. If it is in neither, we fail.
        string swapQuoteId = quoteIds[i].first;
        ext::shared_ptr<MarketDatum> swapMd;
        if (loader_->has(swapQuoteId, asof)) {
            swapMd = loader_->get(swapQuoteId, asof);
        } else if (baseLoader->has(swapQuoteId, asof)) {
            swapMd = baseLoader->get(swapQuoteId, asof);
            loader_->add(swapMd);
        } else {
            QL_FAIL("ParMarket: neither ParMarket loader nor base loader has quote '" << swapQuoteId << "' while "
                "processing average overnight indexed swaps for curve " << curveId);
        }

        // Validation for the swap quote.
        auto swapQuote = ext::dynamic_pointer_cast<SwapQuote>(swapMd);
        QL_REQUIRE(swapQuote, "Market quote, " << swapMd->name() << ", not of type swap in average OIS segment.");
        QL_REQUIRE(swapQuote->startDate() == Null<Date>(), "Swap quote (" << swapMd->name() << ") with fixed start "
            "date is not supported for average ois instrument");

        // Secondly, the basis spread quote.
        string spreadQuoteId = quoteIds[i + 1].first;
        auto spreadMd = parseMarketDatum(asof, spreadQuoteId, dummyValue);
        auto spreadQuote = ext::dynamic_pointer_cast<BasisSwapQuote>(spreadMd);
        QL_REQUIRE(spreadQuote, "ParMarket: quote '" << spreadMd->name() << "' is not a 'BasisSwapQuote' while "
            "processing average overnight indexed swaps for curve " << curveId);

        // Create the average OIS helper.
        auto helper = createAverageOisHelper(swapQuote, spreadQuote, avgOisConvention, onIndex, onIndexTsGiven,
            discYtsh, discYtsGiven, pillarChoice);

        // Get the par spread. Not as straightforward here since the average OIS helper's implied quote gives the fair 
        // fixed rate on the fixed leg of the underlying average OIS swap. We want to determine the fair spread on the 
        // floating leg.
        helper->setTermStructure(yts.get());
        auto avgOis = helper->averageOIS();
        constexpr Spread basisPoint = 1.0e-4;
        Real fairSpread = -avgOis->NPV() / (avgOis->overnightLegBPS() / basisPoint);

        // Add the updated par rate quote to our loader.
        spreadMd->setValue(fairSpread);
        loader_->add(spreadMd);
    }
}

void ParMarket::processSwaps(const ext::shared_ptr<YieldCurveConfig>& curveConfig,
    const ext::shared_ptr<YieldCurveSegment>& segment, const Handle<YieldTermStructure>& ytsh,
    const Handle<YieldTermStructure>& discYtsh) {

    const string& curveId = curveConfig->curveID();

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto swapConvention = conventions->get<IRSwapConvention>(segment->conventionsID());

    // Get specific segment type.
    auto swapSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(swapSegment, "ParMarket: expected a 'SimpleYieldCurveSegment' while "
        "processing swaps for curve " << curveId);

    // We don't allow an explicit projection curve, that is not itself for swaps.
    const string& projCurveId = swapSegment->projectionCurveID();
    if (!projCurveId.empty() && projCurveId != curveId) {
        QL_FAIL("ParMarket: expected projection curve '" << projCurveId << "' to be empty or equal to '" << curveId
            << "' while processing swaps for curve " << curveId);
    }

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.01;
    auto pillarChoice = segment->pillarChoice();
    bool subPeriodSwaps = swapConvention->hasSubPeriod();
    const auto& yts = *ytsh;

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [quoteId, _] : swapSegment->quotes()) {

        // Parse the quote.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto swapQuote = ext::dynamic_pointer_cast<SwapQuote>(md);
        QL_REQUIRE(swapQuote, "ParMarket: quote '" << quoteId << "' is not a 'SwapQuote' while "
            " swaps for curve " << curveId);
        QL_REQUIRE(swapQuote->startDate() == Null<Date>(), "ParMarket: swap quote, " << swapQuote->name()
            << ", has a fixed start date which is not supported for ibor or subperiod swap instruments");

        // Create helper.
        ext::shared_ptr<RateHelper> helper;
        if (subPeriodSwaps) {
            helper = createSubPeriodsSwapHelper(swapQuote, swapConvention, discYtsh, pillarChoice);
        } else {
            helper = createSwapHelper(swapQuote, swapConvention, discYtsh, pillarChoice);
        }

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Real parRate = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        md->setValue(parRate);
        loader_->add(md);
    }
}

void ParMarket::processTenorBasisSwaps(const ext::shared_ptr<YieldCurveConfig>& curveConfig,
    const ext::shared_ptr<YieldCurveSegment>& segment, const Handle<YieldTermStructure>& ytsh,
    const Handle<YieldTermStructure>& discYtsh, bool discYtsGiven, const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    const string& curveId = curveConfig->curveID();
    const string& curveCcy = curveConfig->currency();

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto tbsConvention = conventions->get<TenorBasisSwapConvention>(segment->conventionsID());

    // Get specific segment type.
    auto tbsSegment = ext::dynamic_pointer_cast<TenorBasisYieldCurveSegment>(segment);
    QL_REQUIRE(tbsSegment, "ParMarket: expected a 'TenorBasisYieldCurveSegment' while "
        "processing tenor basis swaps for curve " << curveId);

    // Link pay and receive legs to their associated yield term structures, if given.
    auto [recIndex, recIndexTsGiven] = getIndexWithTs(tbsConvention->receiveIndex(),
        tbsSegment->receiveProjectionCurveID(), curveCcy, parentYcs);
    auto [payIndex, payIndexTsGiven] = getIndexWithTs(tbsConvention->payIndex(),
        tbsSegment->payProjectionCurveID(), curveCcy, parentYcs);

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.0001;
    auto pillarChoice = segment->pillarChoice();
    const auto& yts = *ytsh;

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [quoteId, _] : tbsSegment->quotes()) {

        // Parse the quote.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto tbsQuote = ext::dynamic_pointer_cast<BasisSwapQuote>(md);
        QL_REQUIRE(tbsQuote, "ParMarket: quote '" << quoteId << "' is not a 'BasisSwapQuote' while "
            "processing tenor basis swaps for curve " << curveId);

        // Create the helper.
        auto helper = createTenorBasisSwapHelper(tbsQuote, tbsConvention, discYtsh, discYtsGiven, payIndex,
            payIndexTsGiven, recIndex, recIndexTsGiven, pillarChoice);

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Spread parSpread = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        md->setValue(parSpread);
        loader_->add(md);
    }
}

void ParMarket::processTenorBasisTwoSwaps(const ext::shared_ptr<YieldCurveConfig>& curveConfig,
    const ext::shared_ptr<YieldCurveSegment>& segment, const Handle<YieldTermStructure>& ytsh,
    const Handle<YieldTermStructure>& discYtsh, bool discYtsGiven, const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    const string& curveId = curveConfig->curveID();
    const string& curveCcy = curveConfig->currency();

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto tbsConvention = conventions->get<TenorBasisTwoSwapConvention>(segment->conventionsID());

    // Get specific segment type.
    auto tbsSegment = ext::dynamic_pointer_cast<TenorBasisYieldCurveSegment>(segment);
    QL_REQUIRE(tbsSegment, "ParMarket: expected a 'TenorBasisYieldCurveSegment' while "
        "processing tenor basis swaps for curve " << curveId);

    // Link short and long indices to their associated yield term structures, if given.
    auto [shortIndex, shortIndexTsGiven] = getIndexWithTs(tbsConvention->shortIndex(),
        tbsSegment->receiveProjectionCurveID(), curveCcy, parentYcs);
    auto [longIndex, longIndexTsGiven] = getIndexWithTs(tbsConvention->longIndex(),
        tbsSegment->payProjectionCurveID(), curveCcy, parentYcs);

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.0001;
    auto pillarChoice = segment->pillarChoice();
    const auto& yts = *ytsh;

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [quoteId, _] : tbsSegment->quotes()) {

        // Parse the quote.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto tbsQuote = ext::dynamic_pointer_cast<BasisSwapQuote>(md);
        QL_REQUIRE(tbsQuote, "ParMarket: quote '" << quoteId << "' is not a 'BasisSwapQuote' while "
            "processing tenor basis two swaps for curve " << curveId);

        // Create the helper.
        auto helper = createBasisTwoSwapHelper(tbsQuote, tbsConvention, discYtsh, discYtsGiven, shortIndex,
            shortIndexTsGiven, longIndex, longIndexTsGiven, pillarChoice);

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Spread parSpread = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        md->setValue(parSpread);
        loader_->add(md);
    }
}

void ParMarket::processBmaSwaps(const ext::shared_ptr<YieldCurveConfig>& curveConfig,
    const ext::shared_ptr<YieldCurveSegment>& segment, const Handle<YieldTermStructure>& ytsh,
    const Handle<YieldTermStructure>& discYtsh, const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    const string& curveId = curveConfig->curveID();
    const string& curveCcy = curveConfig->currency();

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto bmaConvention = conventions->get<BMABasisSwapConvention>(segment->conventionsID());

    // Get specific segment type.
    auto bmaSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(bmaSegment, "ParMarket: expected a 'SimpleYieldCurveSegment' while "
        "processing BMA swaps for curve " << curveId);

    // BMA index.
    auto bmaIndex = bmaConvention->bmaIndex();

    // Ibor index.
    auto projYtsh = getBaseMarketYts(bmaSegment->projectionCurveID(), curveCcy, parentYcs->name());
    auto iborIndex = bmaConvention->index()->clone(projYtsh);

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.01;
    auto pillarChoice = segment->pillarChoice();
    const auto& yts = *ytsh;

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [quoteId, _] : bmaSegment->quotes()) {

        // Parse the quote.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto bmaQuote = ext::dynamic_pointer_cast<BMASwapQuote>(md);
        QL_REQUIRE(bmaQuote, "ParMarket: quote '" << quoteId << "' is not a 'BMASwapQuote' while "
            "processing BMA swaps for curve " << curveId);
        QL_REQUIRE(md->quoteType() == MarketDatum::QuoteType::RATIO, "ParMarket: expected market quote ("
            << md->name() << ") to be of quote type ratio while processing BMA swaps for curve " << curveId);

        // Create the helper.
        auto helper = createBmaSwapHelper(bmaQuote, bmaConvention, discYtsh, bmaIndex, iborIndex, pillarChoice);

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Rate parRate = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        md->setValue(parRate);
        loader_->add(md);
    }
}

void ParMarket::processFxForwards(const ext::shared_ptr<YieldCurveConfig>& curveConfig,
    const ext::shared_ptr<YieldCurveSegment>& segment, const Handle<YieldTermStructure>& ytsh,
    const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    const string& curveId = curveConfig->curveID();
    const string& curveCcyCode = curveConfig->currency();
    Currency curveCcy = parseCurrency(curveCcyCode);

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto fxConvention = conventions->get<FXConvention>(segment->conventionsID());

    auto fxfSegment = ext::dynamic_pointer_cast<CrossCcyYieldCurveSegment>(segment);
    QL_REQUIRE(fxfSegment, "ParMarket: expected a 'CrossCcyYieldCurveSegment' while "
        "processing FX forwards for curve " << curveId);

    // Need to retrieve the discount curve in the other currency i.e. not this curve's currency.
    Currency otherCcy;
    if (curveCcy == fxConvention->sourceCurrency()) {
        otherCcy = fxConvention->targetCurrency();
    } else if (curveCcy == fxConvention->targetCurrency()) {
        otherCcy = fxConvention->sourceCurrency();
    } else {
        QL_FAIL("ParMarket: neither currency in FX convention " << fxConvention->id() << " matches the currency of "
            "the curve " << curveId << ".");
    }
    auto otherDisc = getDiscountCurve(fxfSegment->foreignDiscountCurveID(), otherCcy.code(), parentYcs);

    // Need to retrieve the market FX spot rate
    Date asof = baseMarket_->asofDate();
    auto fxSpotQuote = getFxSpotQuote(fxfSegment->spotRateID(), asof,
        *baseMarket_->loader(), *baseMarket_->fxTriangulation());
    Currency fxSpotForCcy = parseCurrency(fxSpotQuote->unitCcy());
    Currency fxSpotDomCcy = parseCurrency(fxSpotQuote->ccy());

    // Determine the spot date and the start and end date of the short FX swaps i.e. ON, TN and SN.
    ShortFxSwapDates fxSwapDates = generateShortFxDates(*fxConvention, asof);
    const Date& spotDate = fxSwapDates.spotDate;
    const Date& tnStartDate = fxSwapDates.tnDates.startDate;
    const Date& tnEndDate = fxSwapDates.tnDates.endDate;
    const Date& snStartDate = fxSwapDates.snDates.startDate;
    const Date& snEndDate = fxSwapDates.snDates.endDate;

    // We may not have ON dates so the logic below needs to check first.
    const auto& onDates = fxSwapDates.onDates;

    // What we use for the settlement calendar depends on whether the FX convention is legacy or new.
    Calendar settlementCalendar;
    if (const auto& sc = fxConvention->settlementConvention())
        // New
        settlementCalendar = sc->settlementCalendar();
    else
        // Legacy
        settlementCalendar = fxConvention->advanceCalendar();

    // In general, tenors >= 1W are relative to spot for FX forwards. We continue to support the case of spot relative 
    // being false for backward compatibility. Using the reference date vs. the adjusted reference date is open to 
    // debate but because the legacy code used the adjusted reference date when spot relative is false, we keep that.
    // If necessary, we can add an additional flag to FXConvention for this.
    Date referenceDate = fxConvention->spotRelative() ? fxSwapDates.spotDate : settlementCalendar.adjust(asof);

    // In the loop below:
    // - store ON, TN or SN quotes in shortFxCache map to be dealt with later
    // - deal with "stanard" FX forwards i.e. those that are not ON, TN or SN.
    using FXTenor = FXForwardQuote::FxFwdString;
    map<FXTenor, ext::shared_ptr<FXForwardQuote>> shortFxCache;
    Real dummyPoints = 0.0001;
    bool isFxBaseCcyCollCcy = otherCcy == fxSpotForCcy;
    auto pillarToUse = pillarChoice(segment->pillarChoice());
    Real fxSpotValue = fxSpotQuote->quote()->value();
    const auto& yts = *ytsh;

    for (const auto& [quoteId, _] : fxfSegment->quotes()) {
        // Parse the quote.
        auto md = parseMarketDatum(asof, quoteId, dummyPoints);
        auto fxfQuote = ext::dynamic_pointer_cast<FXForwardQuote>(md);
        QL_REQUIRE(fxfQuote, "ParMarket: quote '" << quoteId << "' is not a 'FXForwardQuote' while "
            "processing FX forwards for curve " << curveId);

        // Determine if the quote is for ON, TN or SN and store the index into the vector above.
        if ((onDates && matchFxFwdDate(fxfQuote->term(), onDates->endDate))
            || matchFxFwdStringTerm(fxfQuote->term(), FXTenor::ON)) {
            auto [it, inserted] = shortFxCache.emplace(FXTenor::ON, fxfQuote);
            QL_REQUIRE(inserted, "ParMarket: duplicate ON quote while processing FX forwards for curve " << curveId);
        } else if (matchFxFwdDate(fxfQuote->term(), tnEndDate) || matchFxFwdStringTerm(fxfQuote->term(), FXTenor::TN)) {
            auto [it, inserted] = shortFxCache.emplace(FXTenor::TN, fxfQuote);
            QL_REQUIRE(inserted, "ParMarket: duplicate TN quote while processing FX forwards for curve " << curveId);
        } else if (matchFxFwdDate(fxfQuote->term(), snEndDate) || matchFxFwdStringTerm(fxfQuote->term(), FXTenor::SN)) {
            auto [it, inserted] = shortFxCache.emplace(FXTenor::SN, fxfQuote);
            QL_REQUIRE(inserted, "ParMarket: duplicate SN quote while processing FX forwards for curve " << curveId);
        } else {
            // We have "standard" FX swap or forward i.e. not an ON, TN or SN.
            processStandardFxForward(yts, fxSpotQuote->quote(), fxfQuote, referenceDate, fxConvention,
                settlementCalendar, isFxBaseCcyCollCcy, otherDisc, pillarToUse);
        }
    }

    // Now deal with ON, TN and SN quotes, if there are any.
    if (shortFxCache.empty())
        return;

    // If we have both a TN and a SN quote and their dates are the same, remove one of them.
    if (fxSwapDates.tnDates == fxSwapDates.snDates) {
        auto tnIt = shortFxCache.find(FXTenor::TN);
        auto snIt = shortFxCache.find(FXTenor::SN);
        if (tnIt != shortFxCache.end() && snIt != shortFxCache.end()) {
            bool preferTn = fxfSegment->preferTnOverSn();
            WLOG("ParMarket: TN and SN dates (" << io::iso_date(tnStartDate) << ", " << io::iso_date(tnEndDate)
                << ") are the same. Will skip " << (preferTn ? "SN" : "TN") << " because 'preferTnOverSn' is "
                << std::boolalpha << preferTn << " for yield curve " << curveId << ".");
            shortFxCache.erase(preferTn ? snIt : tnIt);
        }
    }

    // If we have both an ON and a SN quote and their dates are the same, mark one of them to be skipped.
    if (onDates && *onDates == fxSwapDates.snDates) {
        auto onIt = shortFxCache.find(FXTenor::ON);
        auto snIt = shortFxCache.find(FXTenor::SN);
        if (onIt != shortFxCache.end() && snIt != shortFxCache.end()) {
            bool preferOn = fxfSegment->preferOnOverSn();
            WLOG("ParMarket: ON and SN dates (" << io::iso_date(snStartDate) << ", " << io::iso_date(snEndDate)
                << ") are the same. Will skip " << (preferOn ? "SN" : "ON") << " because 'preferOnOverSn' is "
                << std::boolalpha << preferOn << " for yield curve " << curveId << ".");
            shortFxCache.erase(preferOn ? snIt : onIt);
        }
    }

    // If the market provides an overnight FX forward quote but we have disallowed it via null ON dates, skip it.
    if (auto onIt = shortFxCache.find(FXTenor::ON); onIt != shortFxCache.end() && !onDates) {
        shortFxCache.erase(onIt);
        WLOG("ParMarket: an ON quote is given in the market data but we will skip it as no ON instrument "
            "should exist on this date for yield curve " << curveId << ".");
    }

    // If we still have a SN quote, process it the same as a standard FX forward quote.
    if (auto snIt = shortFxCache.find(FXTenor::SN); snIt != shortFxCache.end()) {
        processStandardFxForward(yts, fxSpotQuote->quote(), snIt->second, referenceDate, fxConvention,
            settlementCalendar, isFxBaseCcyCollCcy, otherDisc, pillarToUse);
    }

    // Logic used in ON and TN below when short FX swap far leg outright (either spot or TOM) is given.
    auto processShortFx = [isFxBaseCcyCollCcy, &yts, &otherDisc, pillarToUse, &fxConvention, this](
        const Date& startDate, const Date& endDate, const ext::shared_ptr<FXForwardQuote>& fxfQuote,
        Real farLegOutright) {

        // Create the FX swap helper with dummy near leg outright of 1.0.
        // The implied quote will then return a factor equal to: (far_leg_outright / near_leg_outright - 1).
        Handle<Quote> nearLegOutrightOne(ext::make_shared<SimpleQuote>(1.0));
        auto fxSwapHelper = ext::make_shared<FxSwapRateHelper>(fxfQuote->quote(), nearLegOutrightOne,
            startDate, endDate, isFxBaseCcyCollCcy, otherDisc, pillarToUse);

        fxSwapHelper->setTermStructure(yts.get());
        Real factor = fxSwapHelper->impliedQuote();
        Real nearLegOutright = farLegOutright / (factor + 1);

        if (fxfQuote->quoteType() == MarketDatum::QuoteType::PRICE) {
            fxfQuote->setValue(nearLegOutright);
        } else {
            // Points is: far leg outright - outright quote
            fxfQuote->setValue(fxConvention->pointsFactor() * (farLegOutright - nearLegOutright));
        }
        loader_->add(fxfQuote);

        return nearLegOutright;
    };

    // If we still have a TN quote.
    ext::optional<Real> tnOutright;
    if (auto tnIt = shortFxCache.find(FXTenor::TN); tnIt != shortFxCache.end()) {
        if (tnEndDate == spotDate) {
            tnOutright = processShortFx(tnStartDate, tnEndDate, tnIt->second, fxSpotValue);
        } else if (tnEndDate < spotDate) {
            WLOG("ParMarket: cannot add TN quote because its end date, " << io::iso_date(tnEndDate) <<
                ", is before the spot date, " << io::iso_date(spotDate) << " for yield curve " << curveId << ".");
        } else {
            // If TN end date is after spot (unusual), process it the same as a standard FX forward quote.
            processStandardFxForward(yts, fxSpotQuote->quote(), tnIt->second, referenceDate, fxConvention,
                settlementCalendar, isFxBaseCcyCollCcy, otherDisc, pillarToUse);
        }
    }

    // If we still have an ON quote.
    if (auto onIt = shortFxCache.find(FXTenor::ON); onIt != shortFxCache.end()) {

        const Date& onStartDate = onDates->startDate;
        const Date& onEndDate = onDates->endDate;

        if (spotDate == onStartDate) {
            // This should only happen when spot days is 0. Unlikely case in practice.
            // In this case the ON outright and the spot are the FX rate for settlement today => skip ON.
            WLOG("ParMarket: will not use ON quote, because the spot date, " << io::iso_date(spotDate) <<
                ", equals the ON start date, " << io::iso_date(onStartDate) << " and the ON is outright "
                "for yield curve " << curveId << " .");
        } else if (spotDate == onEndDate) {
            // Same logic as is used for TN above when end date is spot.
            processShortFx(onStartDate, onEndDate, onIt->second, fxSpotValue);
        } else if (spotDate == tnEndDate) {
            // We need a TN quote to create the FX points i.e. via TN quote outright - ON outright.
            // If `spotDate == tnEndDate` and we processed TN above, `tnOutright` should be populated.
            if (!tnOutright) {
                WLOG("ParMarket: cannot use ON quote, because the spot date, " << io::iso_date(spotDate) <<
                    ", equals the TN end date, " << io::iso_date(tnEndDate) << ", but there is no TN quote "
                    "for yield curve " << curveId << ".");
            } else {
                processShortFx(onStartDate, onEndDate, onIt->second, *tnOutright);
            }
        } else {
            WLOG("ParMarket: cannot use ON outright quote because cannot generate ON points "
                "from spot date (" << io::iso_date(spotDate) << "), TN dates (" << io::iso_date(tnStartDate)
                << ", " << io::iso_date(tnEndDate) << ") and ON dates (" << io::iso_date(onStartDate)
                << ", " << io::iso_date(onEndDate) << ") for yield curve " << curveId << ".");
        }
    }
}

void ParMarket::processCrossCcyBasisSwaps(const ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
    const ext::shared_ptr<YieldCurveSegment>& segment, const Handle<YieldTermStructure>& ytsh,
    const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    const string& curveId = curveConfig->curveID();
    const string& curveCcy = curveConfig->currency();

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto ccbsConvention = conventions->get<CrossCcyBasisSwapConvention>(segment->conventionsID());

    // Get specific segment type.
    auto ccbsSegment = ext::dynamic_pointer_cast<CrossCcyYieldCurveSegment>(segment);
    QL_REQUIRE(ccbsSegment, "ParMarket: expected a 'CrossCcyYieldCurveSegment' while "
        "processing cross currency basis swaps for curve " << curveId);

    // Is this yield curve on the flat side or spread side
    const string& flatCcy = ccbsConvention->flatIndex()->currency().code();
    bool curveIsFlatLeg = curveCcy == flatCcy;

    // Need to retrieve the base market FX spot rate
    auto fxSpotQuote = getFxSpotQuote(ccbsSegment->spotRateID(), baseMarket_->asofDate(),
        *baseMarket_->loader(), *baseMarket_->fxTriangulation());
    const string& fxSpotForCcy = fxSpotQuote->unitCcy();
    const string& fxSpotDomCcy = fxSpotQuote->ccy();

    // Need to retrieve the discount curve for the other currency leg in the cross currency basis swap.
    const string& otherCcy = fxSpotForCcy == curveCcy ? fxSpotDomCcy : fxSpotForCcy;
    auto otherDisc = getDiscountCurve(ccbsSegment->foreignDiscountCurveID(), otherCcy, parentYcs);

    // Need to retrieve the projection curve for the other currency leg in the cross currency basis swap.
    // If its ID is empty, set it equal to the other currency discount curve.
    auto otherIndex = curveIsFlatLeg ? ccbsConvention->spreadIndex() : ccbsConvention->flatIndex();
    otherIndex = getIndexWithTs(otherIndex, ccbsSegment->foreignProjectionCurveID(), otherDisc, parentYcs);

    // Link the index projection curve on this curve's currency leg of the xccy basis swap if required.
    auto thisIndex = curveIsFlatLeg ? ccbsConvention->flatIndex() : ccbsConvention->spreadIndex();
    thisIndex = getIndexWithTs(thisIndex, ccbsSegment->domesticProjectionCurveID(), curveCcy, parentYcs).first;

    // Get FX convention.
    auto fxConvention = getFxConvention(fxSpotForCcy + fxSpotDomCcy);

    if (ccbsConvention->isResettable()) {
        processCrossCcyResettingBasisSwaps(ccbsSegment, ccbsConvention, ytsh, curveId, fxSpotQuote, fxConvention,
            curveIsFlatLeg, thisIndex, otherDisc, otherIndex);
    } else {
        processCrossCcyNonResettingBasisSwaps(ccbsSegment, ccbsConvention, ytsh, curveId, fxSpotQuote, fxConvention,
            curveIsFlatLeg, thisIndex, otherDisc, otherIndex);
    }
}

void ParMarket::processCrossCcyFixFloatSwaps(const ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
    const ext::shared_ptr<YieldCurveSegment>& segment, const Handle<YieldTermStructure>& ytsh,
    const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    const string& curveId = curveConfig->curveID();
    const string& curveCcy = curveConfig->currency();

    // Get convention for the segment.
    const auto& conventions = InstrumentConventions::instance().conventions();
    auto ccffsConvention = conventions->get<CrossCcyFixFloatSwapConvention>(segment->conventionsID());

    const string& configuredFixedCcy = ccffsConvention->fixedCurrency().code();
    QL_REQUIRE(configuredFixedCcy == curveCcy, "ParMarket: the yield curve currency (" << curveCcy << ") must equal "
        "the cross currency fix float swap's fixed leg currency (" << configuredFixedCcy << ") for curve " << curveId);

    // Get specific segment type.
    auto ccffsSegment = ext::dynamic_pointer_cast<CrossCcyYieldCurveSegment>(segment);
    QL_REQUIRE(ccffsSegment, "YieldCurve: expected a 'CrossCcyYieldCurveSegment' while "
        "processing cross currency fix vs. float swaps for curve " << curveId);

    // Floating leg index and currency.
    auto floatIndex = ccffsConvention->index();
    string floatCcy = floatIndex->currency().code();

    // Discount curve on the floating leg.
    auto floatDisc = getDiscountCurve(ccffsSegment->foreignDiscountCurveID(), floatCcy, parentYcs);

    // Need to retrieve the projection curve for the floating leg.
    // If its ID is empty, set it equal to the floating leg currency discount curve.
    floatIndex = getIndexWithTs(floatIndex, ccffsSegment->foreignProjectionCurveID(), floatDisc, parentYcs);

    // Create the FX spot quote for the helper. The quote needs to be number of units of fixed leg currency for 1 unit 
    // of float leg currency. We convert the market quote here if needed.
    auto fxSpotMd = getFxSpotQuote(ccffsSegment->spotRateID(), baseMarket_->asofDate(),
        *baseMarket_->loader(), *baseMarket_->fxTriangulation());

    bool floatIsFor = fxSpotMd->unitCcy() == floatCcy && fxSpotMd->ccy() == curveCcy;
    QL_REQUIRE(floatIsFor || (fxSpotMd->unitCcy() == curveCcy && fxSpotMd->ccy() == floatCcy),
        "The FX spot market quote " << fxSpotMd->unitCcy() << "/" << fxSpotMd->ccy() << " cannot be used in the "
        "building of the curve " << curveId << ".");

    Handle<Quote> fxSpotQuote = fxSpotMd->quote();
    if (!floatIsFor)
        fxSpotQuote = Handle<Quote>(makeDerivedQuotePtr(fxSpotMd->quote(), [](Real x) { return 1.0 / x; }));

    // Get FX convention.
    string ccyPair = floatIsFor ? floatCcy + curveCcy : curveCcy + floatCcy;
    auto fxConvention = getFxConvention(ccyPair);

    // Fixed leg currency is this curve's currency.
    Currency fixedCcy = parseCurrency(curveCcy);

    if (ccffsConvention->isResettable()) {
        processCrossCcyResettingFixFloatSwaps(ccffsSegment, ccffsConvention, ytsh, curveId, fixedCcy,
            fxSpotQuote, fxConvention, floatDisc, floatIndex);
    } else {
        processCrossCcyNonResettingFixFloatSwaps(ccffsSegment, ccffsConvention, ytsh, curveId, fixedCcy,
            fxSpotQuote, fxConvention, floatDisc, floatIndex);
    }
}

void ParMarket::processStandardFxForward(const ext::shared_ptr<YieldTermStructure>& yts,
    const Handle<Quote>& fxSpotQuote, const ext::shared_ptr<FXForwardQuote>& fxfQuote, const Date& fxSwapStartDate,
    const ext::shared_ptr<FXConvention>& fxConvention, const Calendar& settlementCalendar, bool isFxBaseCcyCollCcy,
    const Handle<YieldTermStructure>& otherDisc, Pillar::Choice pillarToUse) {

    const auto& fxPointsQuote = fxfQuote->quote();
    const auto& fxFwdTerm = fxfQuote->term();
    Date fxSwapEndDate;
    if (isFxFwdDateBased(fxFwdTerm)) {
        // If an explicit maturity date is supplied for the FX forward quote.
        fxSwapEndDate = fxFwdQuoteDate(fxFwdTerm);
    } else {
        Period fxFwdTenor = fxFwdQuoteTenor(fxFwdTerm);
        fxSwapEndDate = settlementCalendar.advance(fxSwapStartDate, fxFwdTenor,
            fxConvention->convention(), fxConvention->endOfMonth());
    }

    // Create the FX swap helper.
    auto fxSwapHelper = ext::make_shared<FxSwapRateHelper>(fxPointsQuote, fxSpotQuote, fxSwapStartDate,
        fxSwapEndDate, isFxBaseCcyCollCcy, otherDisc, pillarToUse);

    // Get the implied points value using our existing termstructure.
    fxSwapHelper->setTermStructure(yts.get());
    Spread points = fxSwapHelper->impliedQuote();

    // Add the updated quote to our loader. The value added depends on whether the FX forward quote is an 
    // outright price quote or a points quote.
    if (fxfQuote->quoteType() == MarketDatum::QuoteType::PRICE) {
        fxfQuote->setValue(fxSpotQuote->value() + points);
    } else {
        fxfQuote->setValue(fxConvention->pointsFactor() * points);
    }
    loader_->add(fxfQuote);
}

void ParMarket::processCrossCcyNonResettingBasisSwaps(
    const ext::shared_ptr<CrossCcyYieldCurveSegment>& ccbsSegment,
    const ext::shared_ptr<CrossCcyBasisSwapConvention>& ccbsConvention,
    const Handle<YieldTermStructure>& ytsh,
    const string& curveId,
    const ext::shared_ptr<FXSpotQuote>& fxSpotQuote,
    const ext::shared_ptr<FXConvention>& fxConvention,
    bool curveIsFlatLeg,
    const ext::shared_ptr<IborIndex>& thisIndex,
    const Handle<YieldTermStructure>& otherDisc,
    const ext::shared_ptr<IborIndex>& otherIndex) {

    // Arrange the flat and spread indices for use in the helper based on `curveIsFlatLeg` value.
    const auto& flatIndex = curveIsFlatLeg ? thisIndex : otherIndex;
    const auto& spreadIndex = curveIsFlatLeg ? otherIndex : thisIndex;

    // Arrange the flat and spread discount curves for use in the helper based on `curveIsFlatLeg` value.
    Handle<YieldTermStructure> thisDisc;
    const auto& flatDiscCurve = curveIsFlatLeg ? thisDisc : otherDisc;
    const auto& spreadDiscCurve = curveIsFlatLeg ? otherDisc : thisDisc;
    bool flatDiscCurveGiven = !curveIsFlatLeg;
    bool spreadDiscCurveGiven = curveIsFlatLeg;

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.0001;
    bool flatIsDomestic = flatIndex->currency().code() == fxSpotQuote->ccy();
    auto pillarChoice = ccbsSegment->pillarChoice();
    const auto& yts = *ytsh;
    const auto& fxQuote = fxSpotQuote->quote();

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [quoteId, _] : ccbsSegment->quotes()) {

        // Parse the quote.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto ccbsQuote = ext::dynamic_pointer_cast<CrossCcyBasisSwapQuote>(md);
        QL_REQUIRE(ccbsQuote, "ParMarket: quote '" << quoteId << "' is not a 'CrossCcyBasisSwapQuote' while "
            "processing cross currency basis swaps for curve " << curveId);

        // Create the helper.
        auto helper = createXccyBasisNonResettingHelper(ccbsQuote, ccbsConvention, fxQuote, fxConvention,
            flatDiscCurve, flatDiscCurveGiven, spreadDiscCurve, spreadDiscCurveGiven, flatIndex, spreadIndex,
            flatIsDomestic, pillarChoice);

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Spread parSpread = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        md->setValue(parSpread);
        loader_->add(md);
    }
}

void ParMarket::processCrossCcyResettingBasisSwaps(
    const ext::shared_ptr<CrossCcyYieldCurveSegment>& ccbsSegment,
    const ext::shared_ptr<CrossCcyBasisSwapConvention>& ccbsConvention,
    const Handle<YieldTermStructure>& ytsh,
    const string& curveId,
    const ext::shared_ptr<FXSpotQuote>& fxSpotQuote,
    const ext::shared_ptr<FXConvention>& fxConvention,
    bool curveIsFlatLeg,
    const ext::shared_ptr<IborIndex>& thisIndex,
    const Handle<YieldTermStructure>& otherDisc,
    const ext::shared_ptr<IborIndex>& otherIndex) {

    // The convention when setting up the cross currency resetting basis swap helper is to call the resetting leg the 
    // "domestic leg" and the constant notional leg the "foreign leg".
    bool resetsOnFlatLeg = ccbsConvention->flatIndexIsResettable();

    // Arrange the domestic and foreign indices for use in the helper based on `resetsOnFlatLeg` value.
    const auto& flatIndex = curveIsFlatLeg ? thisIndex : otherIndex;
    const auto& spreadIndex = curveIsFlatLeg ? otherIndex : thisIndex;
    const auto& domIndex = resetsOnFlatLeg ? flatIndex : spreadIndex;
    const auto& forIndex = resetsOnFlatLeg ? spreadIndex : flatIndex;

    // Arrange the domestic and foreign discount curves for use in the helper based on `resetsOnFlatLeg` value.
    Handle<YieldTermStructure> thisDisc;
    const auto& flatDiscCurve = curveIsFlatLeg ? thisDisc : otherDisc;
    const auto& spreadDiscCurve = curveIsFlatLeg ? otherDisc : thisDisc;
    bool flatDiscCurveGiven = !curveIsFlatLeg;
    bool spreadDiscCurveGiven = curveIsFlatLeg;

    const auto& domDiscCurve = resetsOnFlatLeg ? flatDiscCurve : spreadDiscCurve;
    const auto& forDiscCurve = resetsOnFlatLeg ? spreadDiscCurve : flatDiscCurve;
    bool domDiscCurveGiven = resetsOnFlatLeg ? flatDiscCurveGiven : spreadDiscCurveGiven;
    bool forDiscCurveGiven = resetsOnFlatLeg ? spreadDiscCurveGiven : flatDiscCurveGiven;

    // Domestic and foreign tenors i.e. the Ibor / ON index tenor on the "domestic" and "foreign" leg for the helper.
    const Period& domTenor = resetsOnFlatLeg ? ccbsConvention->flatTenor() : ccbsConvention->spreadTenor();
    const Period& forTenor = resetsOnFlatLeg ? ccbsConvention->spreadTenor() : ccbsConvention->flatTenor();

    // Invert the given FX spot quote if definition of "domestic" and "foreign" for the helper does not align.
    Handle<Quote> finalFxSpotQuote = fxSpotQuote->quote();
    if (forIndex->currency().code() != fxSpotQuote->unitCcy())
        finalFxSpotQuote = Handle<Quote>(makeDerivedQuotePtr(finalFxSpotQuote, [](Real x) { return 1.0 / x; }));

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.0001;
    auto pillarChoice = ccbsSegment->pillarChoice();
    const auto& yts = *ytsh;

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [quoteId, _] : ccbsSegment->quotes()) {

        // Parse the quote.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto ccbsQuote = ext::dynamic_pointer_cast<CrossCcyBasisSwapQuote>(md);
        QL_REQUIRE(ccbsQuote, "ParMarket: quote '" << quoteId << "' is not a 'CrossCcyBasisSwapQuote' while "
            "processing cross currency resetting basis swaps for curve " << curveId);

        // Create the helper.
        auto helper = createXccyBasisResettingHelper(ccbsQuote, ccbsConvention, finalFxSpotQuote, fxConvention,
            domDiscCurve, domDiscCurveGiven, forDiscCurve, forDiscCurveGiven, domIndex, forIndex, domTenor, forTenor,
            resetsOnFlatLeg, pillarChoice);

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Spread parSpread = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        md->setValue(parSpread);
        loader_->add(md);
    }
}

void ParMarket::processCrossCcyNonResettingFixFloatSwaps(
    const ext::shared_ptr<CrossCcyYieldCurveSegment>& ccffsSegment,
    const ext::shared_ptr<CrossCcyFixFloatSwapConvention>& ccffsConvention,
    const Handle<YieldTermStructure>& ytsh,
    const string& curveId,
    const Currency& fixedCcy,
    const Handle<Quote>& fxSpotQuote,
    const ext::shared_ptr<FXConvention>& fxConvention,
    const Handle<YieldTermStructure>& floatDisc,
    const ext::shared_ptr<IborIndex>& floatIndex) {

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.0001;
    auto pillarChoice = ccffsSegment->pillarChoice();
    const auto& yts = *ytsh;

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [quoteId, _] : ccffsSegment->quotes()) {

        // Parse the quote.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto ccffsQuote = ext::dynamic_pointer_cast<CrossCcyFixFloatSwapQuote>(md);
        QL_REQUIRE(ccffsQuote, "ParMarket: quote '" << quoteId << "' is not a 'CrossCcyFixFloatSwapQuote' while "
            "processing cross currency fix float swaps for curve " << curveId);

        // Create the helper.
        auto helper = createXccyFixFloatNonResettingHelper(ccffsQuote, ccffsConvention, fxSpotQuote, fxConvention,
            fixedCcy, floatDisc, floatIndex, pillarChoice);

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Rate parRate = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        md->setValue(parRate);
        loader_->add(md);
    }
}

void ParMarket::processCrossCcyResettingFixFloatSwaps(
    const ext::shared_ptr<CrossCcyYieldCurveSegment>& ccffsSegment,
    const ext::shared_ptr<CrossCcyFixFloatSwapConvention>& ccffsConvention,
    const Handle<YieldTermStructure>& ytsh,
    const string& curveId,
    const Currency& fixedCcy,
    const Handle<Quote>& fxSpotQuote,
    const ext::shared_ptr<FXConvention>& fxConvention,
    const Handle<YieldTermStructure>& floatDisc,
    const ext::shared_ptr<IborIndex>& floatIndex) {

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 0.0001;
    auto pillarChoice = ccffsSegment->pillarChoice();
    bool resetsOnFloatLeg = ccffsConvention->floatIndexIsResettable();
    const auto& yts = *ytsh;

    // For each quote configured, determine its par rate and add it to our loader.
    for (const auto& [quoteId, _] : ccffsSegment->quotes()) {

        // Parse the quote.
        auto md = parseMarketDatum(asof, quoteId, dummyValue);
        auto ccffsQuote = ext::dynamic_pointer_cast<CrossCcyFixFloatSwapQuote>(md);
        QL_REQUIRE(ccffsQuote, "ParMarket: quote '" << quoteId << "' is not a 'CrossCcyFixFloatSwapQuote' while "
            "processing cross currency resetting fix float swaps for curve " << curveId);

        // Create the helper.
        auto helper = createXccyFixFloatResettingHelper(ccffsQuote, ccffsConvention, fxSpotQuote, fxConvention,
            fixedCcy, floatDisc, floatIndex, resetsOnFloatLeg, pillarChoice);

        // Get the par rate using our existing termstructure.
        helper->setTermStructure(yts.get());
        Rate parRate = helper->impliedQuote();

        // Add the updated par rate quote to our loader.
        md->setValue(parRate);
        loader_->add(md);
    }
}

Handle<YieldTermStructure> ParMarket::getBaseMarketYts(const string& curveId, const string& curveCcy,
    const string& parentYcSpecName) {

    string curveSpecName = YieldCurveSpec(curveCcy, curveId).name();
    yieldCurveDependencies_[parentYcSpecName].insert(curveSpecName);
    return baseMarket_->yieldCurveBySpecName(curveSpecName);
}

pair<ext::shared_ptr<IborIndex>, bool> ParMarket::getIndexWithTs(const ext::shared_ptr<IborIndex>& iborIndex,
    const string& projCurveId, const string& projCurveCcy, const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    if (projCurveId.empty() || projCurveId == parentYcs->curveConfigID())
        return {iborIndex, false};

    return {iborIndex->clone(getBaseMarketYts(projCurveId, projCurveCcy, parentYcs->name())), true};
}

pair<ext::shared_ptr<OvernightIndex>, bool> ParMarket::getIndexWithTs(const ext::shared_ptr<OvernightIndex>& onIndex,
    const std::string& projCurveId, const std::string& projCurveCcy, const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    if (projCurveId.empty() || projCurveId == parentYcs->curveConfigID())
        return {onIndex, false};

    auto projYtsh = getBaseMarketYts(projCurveId, projCurveCcy, parentYcs->name());
    auto cloned = ext::dynamic_pointer_cast<OvernightIndex>(onIndex->clone(projYtsh));
    QL_REQUIRE(cloned, "ParMarket: expected the cloned index for the projection curve, " << projCurveId <<
        ", required in the building of the curve, " << parentYcs->curveConfigID() << ", to be an overnight index.");
    return {cloned, true};
}

ext::shared_ptr<IborIndex> ParMarket::getIndexWithTs(const ext::shared_ptr<IborIndex>& iborIndex,
    const string& projCurveId, const Handle<YieldTermStructure>& discYtsh,
    const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    if (projCurveId.empty())
        return iborIndex->clone(discYtsh);

    return iborIndex->clone(getBaseMarketYts(projCurveId, iborIndex->currency().code(), parentYcs->name()));
}

Handle<YieldTermStructure> ParMarket::getDiscountCurve(const string& discCurveId, const string& discCurveCcy,
    const ext::shared_ptr<YieldCurveSpec>& parentYcs) {

    if (!discCurveId.empty())
        return getBaseMarketYts(discCurveId, discCurveCcy, parentYcs->name());

    // Fall back on the discount curve in the discount curve currency if no discount curve ID given.
    // Look up the `inccy` configuration discount curve. It falls back to `default` if no `inccy`.
    DLOG("YieldCurve: no discount curve provided for building curve " << parentYcs->curveConfigID()
        << ", looking up the inccy curve in the market.");
    yieldCurveDependencies_[parentYcs->name()].insert(fallbackDiscountSpecs_.at(discCurveCcy));
    return baseMarket_->discountCurve(discCurveCcy, Market::inCcyConfiguration);
}

vector<ext::shared_ptr<MarketDatum>> ParMarket::getFutureQuotes(
    const ext::shared_ptr<SimpleYieldCurveSegment>& futureSegment) {

    // Additional variables used in the loop below.
    Date asof = baseMarket_->asofDate();
    Real dummyValue = 1.0;
    auto baseLoader = baseMarket_->loader();

    // Par market does not generate convexity adjustment quotes for futures but if they are configured in the curve
    // configuration, be it the original curve configuration or a redefined par curve configuration, they will be
    // looked up in the original market data loader_ and should be available.
    bool inclConvexityAdj = futureSegment->includeConvexityAdjustment();

    // Collect the future price and convexity quotes.
    vector<ext::shared_ptr<MarketDatum>> quotes;

    for (const auto& [quoteId, _] : futureSegment->quotes()) {

        auto md = parseMarketDatum(asof, quoteId, dummyValue);

        if (md->quoteType() == MarketDatum::QuoteType::PRICE) {
            // If it is a price quote, we add it with its dummy value since we will be implying the actual value later.
            quotes.push_back(md);
        } else if (md->quoteType() == MarketDatum::QuoteType::CONVEXITY_ADJUSTMENT) {
            // If it is a convexity adjustment and they are included, the loader must have the value.
            if (inclConvexityAdj) {
                QL_REQUIRE(baseLoader->has(quoteId, asof), "ParMarket: future convexity adjustments are included but "
                    "cannot find " << quoteId << " in the market.");
                quotes.push_back(baseLoader->get(quoteId, asof));
            }
        } else {
            QL_FAIL("ParMarket: future quote type (" << md->quoteType() << ") must be PRICE or CONVEXITY_ADJUSTMENT.");
        }
    }

    return quotes;
}

std::ostream& operator<<(std::ostream& os, const ParMarket::CurveSetupKey& k) {
    return os << '(' << k.type << ", " << k.name << ", " << k.curveId << ", " << k.parCurveId << ')';
}

std::ostream& operator<<(std::ostream& os, const ParMarket::CurveKey& k) {
    return os << '(' << k.type << ", " << k.name << ')';
}

} // namespace analytics
} // namespace ore
