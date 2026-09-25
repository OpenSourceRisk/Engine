/*
 Copyright (C) 2017 Quaternion Risk Management Ltd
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

#include <boost/make_shared.hpp>
#include <orea/scenario/sensitivityscenariodata.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/utilities/conventionparsers.hpp>
#include <ored/utilities/to_string.hpp>
#include <ored/utilities/xmlutils.hpp>
#include <ored/configuration/conventions.hpp>

using ore::data::parseBool;
using ore::data::to_string;
using ore::data::XMLDocument;
using ore::data::XMLNode;
using ore::data::XMLUtils;
using std::map;
using std::string;

using namespace QuantLib;

namespace ore {
namespace analytics {

namespace {

void updateFutureExpiries(ore::analytics::SensitivityScenarioData::CurveShiftParData& data, const std::string& curveName) {
    for (size_t i = 0; i < data.shiftTenors.size(); ++i) {
        if (auto p = std::get_if<IrFutureExpiryYearMonth>(&data.shiftTenors[i])) {
            QL_REQUIRE(data.shiftTenors.size() == data.parInstruments.size(),
                       "number of shift tenors and par instruments must be the same for curve " << curveName);
            auto it = data.parInstrumentConventions.find(data.parInstruments[i]);
            QL_REQUIRE(it != data.parInstrumentConventions.end(),
                       "par instrument " << data.parInstruments[i]
                                         << " not found in par instrument conventions for curve " << curveName);
            string conventionName = it->second;
            auto [found, convention] = ore::data::InstrumentConventions::instance().conventions()->get(
                conventionName, ore::data::Convention::Type::Future);
            QL_REQUIRE(found, "convention " << conventionName << " not found for par instrument "
                                            << data.parInstruments[i] << " for curve " << curveName);
            auto irFutureConvention = QuantLib::ext::dynamic_pointer_cast<ore::data::FutureConvention>(convention);
            p->setConvention(irFutureConvention);
        }
    }
}

void checkUniqueKeys(const vector<string>& keys, const string& shiftAttr, const string& nodeName) {
    QL_REQUIRE(keys.size() == set<string>(keys.begin(), keys.end()).size(), "SensitivityScenarioData: non-unique "
        "attributes for " << shiftAttr << " in node '" << nodeName << "'");
}

void validateLinkedCurveType(const string& type, const string& parentNodeName, const string& parentKey) {

    static const set<string> validTypes{
        "DiscountCurve",
        "IndexCurve",
        "YieldCurve",
        "DividendYieldCurve"
    };

    QL_REQUIRE(validTypes.contains(type), "LinkedCurve node in " << parentNodeName << " " << parentKey
        << " has an invalid 'type' attribute. Allowable values are: " << to_string(validTypes));
}

} // namespace

using RFType = RiskFactorKey::KeyType;
using ShiftData = SensitivityScenarioData::ShiftData;
using ParDefinition = SensitivityScenarioData::ParDefinition;
using CurveShiftDirectParData = SensitivityScenarioData::CurveShiftDirectParData;
using ShiftDetails = SensitivityScenarioData::ShiftDetails;

ShiftType ShiftData::getShiftType(const string& key) const {
    if (auto it = keyedShiftType.find(key); it != keyedShiftType.end())
        return it->second;
    return shiftType;
}

Real ShiftData::getShiftSize(const string& key) const {
    if (auto it = keyedShiftSize.find(key); it != keyedShiftSize.end())
        return it->second;
    return shiftSize;
}

ShiftScheme ShiftData::getShiftScheme(const string& key) const {
    if (auto it = keyedShiftScheme.find(key); it != keyedShiftScheme.end())
        return it->second;
    return shiftScheme;
}

ParDefinition::ParDefinition(std::string quoteRegexStr, ext::optional<string> name)
    : quoteRegexStr(std::move(quoteRegexStr)), name(std::move(name)) {

    try {
        quoteRegex.emplace(this->quoteRegexStr);
    } catch (const std::regex_error& e) {
        string optReference = this->name ? " (" + *this->name + ") " : " ";
        WLOG("ParDefinition: invalid quote regex '" << this->quoteRegexStr << "' (" << e.what() << "). "
            "Par definition" << optReference << "will not match any quotes.");
    }
}

bool SensitivityScenarioData::ParDefinition::appliesToQuote(const string& quoteName) const {
    if (quoteRegex)
        return std::regex_match(quoteName, *quoteRegex);
    return quotes.contains(quoteName);
}

CurveShiftDirectParData::CurveShiftDirectParData(string curveId, string parCurveId, Groupings groupings)
    : curveId(std::move(curveId)), parCurveId(std::move(parCurveId)), groupings(std::move(groupings)) {
    validate();
}

void CurveShiftDirectParData::validate() const {
    if (groupings.empty())
        return;

    // A grouping with an empty name means shift each par rate in the grouping pointwise and the sensitivity 
    // description is then the par rate quote name. If a grouping has a name, it means shift all par rates in the 
    // grouping _simultaneously_ and the sensitivity description is the group name.
    if (groupings.contains("")) {
        QL_REQUIRE(groupings.size() == 1, "If CurveShiftDirectParData has a grouping with an empty name,"
            " it should be the only grouping.");
    }
}

bool CurveShiftDirectParData::isPointwise() const {
    return groupings.empty() || (groupings.size() == 1 && groupings.contains(""));
}

ShiftDetails CurveShiftDirectParData::getShift(const string& quoteName, const string& shiftKey,
    const string& groupName) const {

    if (!groupName.empty() && groupings.empty()) {
        WLOG("CurveShiftDirectParData: group name '" << groupName << "' is not empty but there are no groupings."
            " Will use default 0 shift.");
        return {};
    }

    if (!groupings.empty() && !groupings.contains(groupName)) {
        WLOG("CurveShiftDirectParData: group name '" << groupName << "' not found in groupings."
            " Will use default 0 shift.");
        return {};
    }

    // If there are no groupings, take the single top level shift type and shift size.
    if (groupings.empty()) {
        return { getShiftType(shiftKey), getShiftSize(shiftKey), true };
    }

    // If there are groupings, return the shift type and value from the grouping with groupName.
    return getShift(quoteName, shiftKey, groupings.at(groupName), groupName);
}

ShiftDetails CurveShiftDirectParData::getShift(const string& quoteName, const string& shiftKey,
    const ParDefinitions& defns, const string& groupName) const {

    // Determine the definitions within `defns` that apply to our `quoteName`.
    // Store the index into the vector `defns` for each such definition in `applicableDefnIndices`.
    set<Size> applicableDefnIndices;
    for (Size i = 0; i < defns.size(); ++i) {
        if (defns.at(i).appliesToQuote(quoteName)) {
            applicableDefnIndices.insert(i);
        }
    }

    // It is acceptable for a quote to not be covered by any definition in a Grouping.
    // Return the default 0 shift for `quoteName` in this case.
    if (applicableDefnIndices.empty())
        return {};

    // We expect the set `applicableDefnIndices` to contain exactly one element i.e. that our quote is covered by
    // exactly one definition. We log a warning if is covered by more than one definition in a Grouping and return 
    // the default 0 shift for `quoteName`.
    if (applicableDefnIndices.size() > 1) {

        vector<string> defnNames;
        defnNames.reserve(applicableDefnIndices.size());
        for (auto defnIdx : applicableDefnIndices) {
            const auto& optName = defns.at(defnIdx).name;
            defnNames.emplace_back(optName ? *optName : "defn_" + to_string(defnIdx));
        }

        WLOG("CurveShiftDirectParData: quote name '" << quoteName << "' is covered by " << applicableDefnIndices.size()
            << " definitions in group '" << groupName << "' (" << to_string(defnNames)
            << ") but exactly one is expected. Will use default 0 shift.");

        return {};
    }

    // Return the shift scheme, shift type and shift value from the relevant group and definition.
    const auto& defn = defns.at(*applicableDefnIndices.begin());
    return { defn.getShiftType(shiftKey), defn.getShiftSize(shiftKey), true };
}

void SensitivityScenarioData::shiftDataFromXML(XMLNode* child, ShiftData& data, bool ignoreShiftScheme) {

    // Read in the shift types, sizes, schemes for all keys
    vector<string> shiftTypeKeys;
    vector<string> shiftSizeKeys;
    vector<string> shiftSchemeKeys;

    auto shiftTypes = XMLUtils::getChildrenValuesWithAttributes(child, "", "ShiftType", "key", shiftTypeKeys);
    auto shiftSizes = XMLUtils::getChildrenValuesWithAttributes<Real>(child, "", "ShiftSize", "key", shiftSizeKeys,
        &ore::data::parseReal);
    auto shiftSchemes = XMLUtils::getChildrenValuesWithAttributes(child, "", "ShiftScheme", "key", shiftSchemeKeys);

    string nodeName = XMLUtils::getNodeName(child);
    checkUniqueKeys(shiftTypeKeys, "ShiftType", nodeName);
    checkUniqueKeys(shiftSizeKeys, "ShiftSize", nodeName);
    checkUniqueKeys(shiftSchemeKeys, "ShiftScheme", nodeName);

    // Extract the parameter without attribute for ShiftType and ShiftSize. These nodes without attribute are mandatory.
    auto noAttrValue = [&nodeName](const auto& keys, const auto& values, const string& name) {
        auto it = std::find(keys.begin(), keys.end(), "");
        QL_REQUIRE(it != keys.end(), "SensitivityScenarioData: no " << name
            << " without attribute defined in node '" << nodeName << "'");
        return values.at(std::distance(keys.begin(), it));
    };
    data.shiftType = QuantExt::parseShiftType(noAttrValue(shiftTypeKeys, shiftTypes, "ShiftType"));
    data.shiftSize = noAttrValue(shiftSizeKeys, shiftSizes, "ShiftSize");

    // Extract the parameter with attribute for ShiftType and ShiftSize.
    for (Size i = 0; i < shiftTypeKeys.size(); ++i) {
        if (!shiftTypeKeys[i].empty()) {
            data.keyedShiftType[shiftTypeKeys[i]] = QuantExt::parseShiftType(shiftTypes[i]);
        }
    }
    for (Size i = 0; i < shiftSizeKeys.size(); ++i) {
        if (!shiftSizeKeys[i].empty()) {
            data.keyedShiftSize[shiftSizeKeys[i]] = shiftSizes[i];
        }
    }

    // If asked to ignore the ShiftScheme, return now with warning if a ShiftScheme is defined in the XML.
    if (ignoreShiftScheme) {
        if (!shiftSchemeKeys.empty()) {
            WLOG("SensitivityScenarioData: ShiftScheme should not be defined in node '" << nodeName << "'. "
                "It will be ignored anyway.");
        }
        return;
    }

    // Extract the parameter without attribute for ShiftScheme if present.
    auto schemeIt = std::find(shiftSchemeKeys.begin(), shiftSchemeKeys.end(), "");
    data.shiftScheme = schemeIt == shiftSchemeKeys.end() ? ShiftScheme::Forward
        : QuantExt::parseShiftScheme(shiftSchemes.at(std::distance(shiftSchemeKeys.begin(), schemeIt)));

    // Extract the parameter with attribute for ShiftScheme.
    for (Size i = 0; i < shiftSchemeKeys.size(); ++i) {
        if (!shiftSchemeKeys[i].empty()) {
            data.keyedShiftScheme[shiftSchemeKeys[i]] = QuantExt::parseShiftScheme(shiftSchemes[i]);
        }
    }
}

void SensitivityScenarioData::curveShiftDataFromXML(XMLNode* child, CurveShiftData& data, const string& key) {
    shiftDataFromXML(child, data);
    data.shiftTenors = ore::data::parseListOfValues<ScenarioCurvePillar>(
        XMLUtils::getChildValue(child, "ShiftTenors", true), &parseScenarioCurvePillar);
}

ext::shared_ptr<SensitivityScenarioData::CurveShiftDirectParData> SensitivityScenarioData::curveShiftDataFromXML(
    XMLNode* parentNode, XMLNode* parShiftNode, const string& name) {

    // Node name, e.g. IndexCurve, DiscountCurve, etc., for error messages below.
    string nodeName = XMLUtils::getNodeName(parentNode);

    // Must supply a curve ID. This is the curve ID that is used to look up the curve defn. in curve configurations.
    string curveId = XMLUtils::getChildValue(parShiftNode, "CurveId");
    QL_REQUIRE(!curveId.empty(), "ParShift node for " << nodeName << " " << name
        << " does not provide a non-empty 'CurveId' value.");

    string parCurveId = XMLUtils::getChildValue(parShiftNode, "ParCurveId");

    // Create the partial result to be updated below.
    auto result = ext::make_shared<CurveShiftDirectParData>(curveId, parCurveId);

    // Populate any linked curves.
    populateLinkedCurves(parentNode, *result, name);

    // If the parent node has a 'ShiftTenors' node, we use it and it overrides everything else.
    XMLNode* shiftTenorsNode = XMLUtils::getChildNode(parentNode, "ShiftTenors");
    if (shiftTenorsNode) {
        curveShiftDataFromXML(parentNode, *result, name);
        return result;
    }

    XMLNode* groupingsNode = XMLUtils::getChildNode(parShiftNode, "Groupings");
    if (!groupingsNode) {
        // It there is no Groupings node, the same ShiftType, ShiftSize and ShiftScheme is used for all par quotes 
        // and should be read from main node as usual.
        shiftDataFromXML(parentNode, *result);
        return result;
    }

    // If we have a Groupings node containing a Grouping for different blocks of par rates, we still need to 
    // determine the ShiftScheme from the main node - this ensures that we only have one value for it. We log a warning 
    // below if a Definition node within Grouping provides its own ShiftScheme node.
    vector<string> schemeKeys;
    auto schemes = XMLUtils::getChildrenValuesWithAttributes(parentNode, "", "ShiftScheme", "key", schemeKeys);
    checkUniqueKeys(schemeKeys, "ShiftScheme", nodeName);
    for (Size i = 0; i < schemeKeys.size(); ++i) {
        if (!schemeKeys[i].empty()) {
            result->keyedShiftScheme[schemeKeys[i]] = QuantExt::parseShiftScheme(schemes[i]);
        }
    }

    // Read the Definition nodes within each Grouping node.
    bool ignoreShiftScheme = true;
    for (XMLNode* groupingNode : XMLUtils::children(groupingsNode, "Grouping")) {

        // Name of the grouping. May be empty if there is only one Grouping.
        string groupingName = XMLUtils::getAttribute(groupingNode, "name");

        XMLNode* definitionsNode = XMLUtils::getChildNode(groupingNode, "Definitions");
        QL_REQUIRE(definitionsNode, "ParShift node for " << nodeName << " " << name
            << " has a Grouping node ('" << groupingName << "') with no child Definitions nodes.");

        vector<ParDefinition> definitions;
        for (XMLNode* definitionNode : XMLUtils::children(definitionsNode, "Definition")) {

            // Definition node has an optional attribute "name" that can be used for diagnostics.
            ext::optional<string> defnName;
            if (XMLUtils::hasAttribute(definitionNode, "name"))
                defnName = XMLUtils::getAttribute(definitionNode, "name");

            // Need either a QuoteRegex or Quotes node to construct a ParDefinition.
            string quoteRegex = XMLUtils::getChildValue(definitionNode, "QuoteRegex");
            vector<string> quotesVec = XMLUtils::getChildrenValues(definitionNode, "Quotes", "Quote");
            QL_REQUIRE(!quoteRegex.empty() || !quotesVec.empty(), "ParShift node for " << nodeName << " " << name
                << " has a 'Definition' without a 'QuoteRegex' or 'Quotes'.");
            if (!quoteRegex.empty()) {
                definitions.emplace_back(quoteRegex, defnName);
            } else {
                definitions.emplace_back(set<string>{quotesVec.begin(), quotesVec.end()}, defnName);
            }

            // Now update the ParDefinition with ShiftType and ShiftSize.
            shiftDataFromXML(definitionNode, definitions.back(), ignoreShiftScheme);
        }

        QL_REQUIRE(definitions.size() > 0, "ParShift node for " << nodeName << " " << name << " has a Grouping "
            "node ('" << groupingName << "') with a Definitions node but it has no child Definition nodes.");

        auto [it, inserted] = result->groupings.try_emplace(groupingName, std::move(definitions));
        QL_REQUIRE(inserted, "ParShift node for " << nodeName << " " << name << " has multiple Grouping "
            "nodes with the same name '" << groupingName << "'.");
    }

    result->validate();

    return result;
}

void SensitivityScenarioData::populateLinkedCurves(XMLNode* child, CurveShiftData& data, const string& key) {

    // Read in the linked curve if any.
    XMLNode* linkedCurvesNode = XMLUtils::getChildNode(child, "LinkedCurves");
    if (!linkedCurvesNode)
        return;

    string nodeName = XMLUtils::getNodeName(child);
    for (XMLNode* linkedCurveNode : XMLUtils::children(linkedCurvesNode, "LinkedCurve")) {

        QL_REQUIRE(XMLUtils::hasAttribute(linkedCurveNode, "type"), "LinkedCurve node in " << nodeName << " "
            << key << " is missing the 'type' attribute.");
        string type = XMLUtils::getAttribute(linkedCurveNode, "type");
        validateLinkedCurveType(type, nodeName, key);

        QL_REQUIRE(XMLUtils::hasAttribute(linkedCurveNode, "identifier"), "LinkedCurve node in " << nodeName << " "
            << key << " is missing the 'identifier' attribute.");
        string id = XMLUtils::getAttribute(linkedCurveNode, "identifier");
        QL_REQUIRE(!id.empty(), "LinkedCurve node in " << nodeName << " " << key
            << " has an empty 'identifier' attribute.");

        CurveShiftData::CurveId parentCurveId{ nodeName, key };
        CurveShiftData::CurveId curveId{ type, id };
        QL_REQUIRE(curveId != parentCurveId, "LinkedCurve node in " << nodeName << " "
            << key << " is pointing at itself.");
        if (auto it = linkedCurveToParentCurve_.find(curveId); it != linkedCurveToParentCurve_.end()) {
            WLOG("Could not add linked curve (" << type << ", " << id << ") for (" << nodeName << ", " << key
                << ") because it was linked to (" << it->second.first << ", " << it->second.second << ")");
        } else {
            data.linkedCurves.insert(curveId);
            linkedCurveToParentCurve_.emplace(curveId, CurveShiftData::CurveId{ nodeName, key });
        }
    }
}

void SensitivityScenarioData::yieldCurveShiftDataFromXML(XMLNode* node, const string& containerName,
    const string& childName, const string& keyAttr, map<string, ext::shared_ptr<CurveShiftData>>& shiftDataMap) {

    XMLNode* curves = XMLUtils::getChildNode(node, containerName);
    if (!curves)
        return;

    for (XMLNode* child : XMLUtils::children(curves, childName)) {
        string key = XMLUtils::getAttribute(child, keyAttr);
        ext::shared_ptr<CurveShiftData> data;
        if (XMLNode* psNode = XMLUtils::getChildNode(child, "ParShift"); psNode) {
            data = curveShiftDataFromXML(child, psNode, key);
            // We cannot have par conversion and direct par shifts in the same run.
            directPar_ = true;
            parConversion_ = false;
        } else {
            data = ext::make_shared<CurveShiftData>();
            curveShiftDataFromXML(child, *data, key);
        }
        shiftDataMap[key] = data;
    }
}

void SensitivityScenarioData::intradayPowerShiftDataFromXML(XMLNode* child, IntradayPowerShiftData& data) {
    shiftDataFromXML(child, data);
    data.shiftTenors = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftTenors", true);
}

void SensitivityScenarioData::volShiftDataFromXML(XMLNode* child, VolShiftData& data, const bool requireShiftStrikes) {
    shiftDataFromXML(child, data);
    data.shiftExpiries = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftExpiries", true);
    data.shiftStrikes = XMLUtils::getChildrenValuesAsDoublesCompact(child, "ShiftStrikes", requireShiftStrikes);
    if (data.shiftStrikes.size() == 0)
        data.shiftStrikes = {0.0};

    // Set data.isRelative if it is provided explicitly
    if (XMLNode* n = XMLUtils::getChildNode(child, "IsRelative")) {
        data.isRelative = parseBool(XMLUtils::getNodeValue(n));
    }
}

void SensitivityScenarioData::shiftDataToXML(XMLDocument& doc, XMLNode* node, const ShiftData& data,
    bool ignoreShiftScheme) const {

    XMLUtils::addChild(doc, node, "ShiftType", ore::data::to_string(data.shiftType));
    for (auto const& [k, v] : data.keyedShiftType)
        XMLUtils::addChild(doc, node, "ShiftType", ore::data::to_string(v), "key", k);
    XMLUtils::addChild(doc, node, "ShiftSize", data.shiftSize);
    for (auto const& [k, v] : data.keyedShiftSize)
        XMLUtils::addChild(doc, node, "ShiftSize", XMLUtils::convertToString(v), "key", k);

    if (ignoreShiftScheme)
        return;

    XMLUtils::addChild(doc, node, "ShiftScheme", ore::data::to_string(data.shiftScheme));
    for (auto const& [k, v] : data.keyedShiftScheme)
        XMLUtils::addChild(doc, node, "ShiftScheme", ore::data::to_string(v), "key", k);
}

void SensitivityScenarioData::curveShiftDataToXML(XMLDocument& doc, XMLNode* node, const CurveShiftData& data) const {
    shiftDataToXML(doc, node, data);
    XMLUtils::addGenericChildAsList(doc, node, "ShiftTenors", data.shiftTenors);

    if (data.linkedCurves.empty())
        return;

    XMLNode* linkedCurvesNode = XMLUtils::addChild(doc, node, "LinkedCurves");
    for (const auto& [type, id] : data.linkedCurves) {
        XMLNode* linkedCurveNode = XMLUtils::addChild(doc, linkedCurvesNode, "LinkedCurve");
        XMLUtils::addAttribute(doc, linkedCurveNode, "type", type);
        XMLUtils::addAttribute(doc, linkedCurveNode, "identifier", id);
    }
}

void SensitivityScenarioData::curveShiftDataToXML(XMLDocument& doc, XMLNode* node,
    const CurveShiftDirectParData& data) const {

    XMLNode* parShiftNode = XMLUtils::addChild(doc, node, "ParShift");
    XMLUtils::addChild(doc, parShiftNode, "CurveId", data.curveId);
    if (!data.parCurveId.empty())
        XMLUtils::addChild(doc, parShiftNode, "ParCurveId", data.parCurveId);

    if (!data.shiftTenors.empty()) {
        curveShiftDataToXML(doc, node, data);
        return;
    }

    if (data.groupings.empty()) {
        shiftDataToXML(doc, node, data);
        return;
    }

    XMLUtils::addChild(doc, node, "ShiftScheme", to_string(data.shiftScheme));
    for (const auto& [k, v] : data.keyedShiftScheme)
        XMLUtils::addChild(doc, node, "ShiftScheme", to_string(v), "key", k);

    XMLNode* groupingsNode = XMLUtils::addChild(doc, parShiftNode, "Groupings");
    bool ignoreShiftScheme = true;
    for (const auto& [groupingName, parDefinitions] : data.groupings) {

        XMLNode* groupingNode = XMLUtils::addChild(doc, groupingsNode, "Grouping");
        XMLUtils::addAttribute(doc, groupingNode, "name", groupingName);

        XMLNode* defnsNode = XMLUtils::addChild(doc, groupingsNode, "Definitions");

        for (const auto& defn : parDefinitions) {

            XMLNode* defnNode = XMLUtils::addChild(doc, defnsNode, "Definition");

            if (defn.name)
                XMLUtils::addAttribute(doc, defnNode, "name", *defn.name);

            if (defn.quoteRegex) {
                XMLUtils::addChild(doc, defnNode, "QuoteRegex", defn.quoteRegexStr);
            } else {
                XMLNode* quotesNode = XMLUtils::addChild(doc, defnNode, "Quotes");
                for (const string& quote : defn.quotes)
                    XMLUtils::addChild(doc, quotesNode, "Quote", quote);
            }

            shiftDataToXML(doc, defnNode, defn, ignoreShiftScheme);
        }
    }
}

void SensitivityScenarioData::yieldCurveShiftDataToXML(XMLDocument& doc, XMLNode* root, const string& containerName,
    const string& childName, const string& keyAttr,
    const map<string, ext::shared_ptr<CurveShiftData>>& shiftDataMap) const {

    if (shiftDataMap.empty())
        return;

    DLOG("toXML for " << containerName);
    XMLNode* parent = XMLUtils::addChild(doc, root, containerName);
    for (const auto& [keyName, csd] : shiftDataMap) {
        XMLNode* node = XMLUtils::addChild(doc, parent, childName);
        XMLUtils::addAttribute(doc, node, keyAttr, keyName);
        if (auto csdpd = ext::dynamic_pointer_cast<CurveShiftDirectParData>(csd))
            curveShiftDataToXML(doc, node, *csdpd);
        else
            curveShiftDataToXML(doc, node, *csd);
    }
}

void SensitivityScenarioData::intradayPowerShiftDataToXML(XMLDocument& doc, XMLNode* node,
                                                          const IntradayPowerShiftData& data) const {
    shiftDataToXML(doc, node, data);
    XMLUtils::addGenericChildAsList(doc, node, "ShiftTenors", data.shiftTenors);
}

void SensitivityScenarioData::volShiftDataToXML(XMLDocument& doc, XMLNode* node, const VolShiftData& data) const {
    shiftDataToXML(doc, node, data);
    XMLUtils::addGenericChildAsList(doc, node, "ShiftExpiries", data.shiftExpiries);
    XMLUtils::addChild(doc, node, "ShiftStrikes", data.shiftStrikes);
}

const ShiftData& SensitivityScenarioData::shiftData(const RiskFactorKey::KeyType& keyType, const string& name) const {
    // Not nice but not spending time refactoring the class now.
    switch (keyType) {
    case RFType::DiscountCurve:
        return *discountCurveShiftData().at(name);
    case RFType::IndexCurve:
        return *indexCurveShiftData().at(name);
    case RFType::YieldCurve:
        return *yieldCurveShiftData().at(name);
    case RFType::FXSpot:
        return *fxShiftData().at(name);
    case RFType::SwaptionVolatility:
        return *swaptionVolShiftData().at(name);
    case RFType::YieldVolatility:
        return *yieldVolShiftData().at(name);
    case RFType::OptionletVolatility:
        return *capFloorVolShiftData().at(name);
    case RFType::FXVolatility:
        return *fxVolShiftData().at(name);
    case RFType::CDSVolatility:
        return *cdsVolShiftData().at(name);
    case RFType::BaseCorrelation:
        return *baseCorrelationShiftData().at(name);
    case RFType::ZeroInflationCurve:
        return *zeroInflationCurveShiftData().at(name);
    case RFType::SurvivalProbability:
        return *creditCurveShiftData().at(name);
    case RFType::YoYInflationCurve:
        return *yoyInflationCurveShiftData().at(name);
    case RFType::YoYInflationCapFloorVolatility:
        return *yoyInflationCapFloorVolShiftData().at(name);
    case RFType::ZeroInflationCapFloorVolatility:
        return *zeroInflationCapFloorVolShiftData().at(name);
    case RFType::EquitySpot:
        return *equityShiftData().at(name);
    case RFType::EquityVolatility:
        return *equityVolShiftData().at(name);
    case RFType::DividendYield:
        return *dividendYieldShiftData().at(name);
    case RFType::CommodityCurve:
        return *commodityCurveShiftData().at(name);
    case RFType::IntradayPowerCurve:
        return *intradayPowerCurveShiftData().at(name);
    case RFType::CommodityVolatility:
        return *commodityVolShiftData().at(name);
    case RFType::SecuritySpread:
        return *securityShiftData().at(name);
    case RFType::Correlation:
        return *correlationShiftData().at(name);
    case RFType::BondFutureVolatility:
        return *bondFutureVolShiftData().at(name);
    default:
        QL_FAIL("Cannot return shift data for key type: " << keyType);
    }
}

void SensitivityScenarioData::fromXML(XMLNode* root) {
    XMLNode* node = XMLUtils::locateNode(root, "SensitivityAnalysis");
    XMLUtils::checkNode(node, "SensitivityAnalysis");

    DLOG("Get optional set of risk factor key types that are excluded from par conversion");
    vector<string> types = XMLUtils::getChildrenValues(node, "ParConversionExcludes", "Type", false);
    if (types.size() > 0) {
        for (Size i = 0; i < types.size(); ++i)
            parConversionExcludes_.insert(QuantExt::parseRiskFactorKeyType(types[i]));
    }

    parConversionExcludeFixings_ = XMLUtils::getChildValue(node, "ParSensiRemoveFixing", false, ".*");

    DLOG("Get par conversion matrix regularisation mode");
    string parConversionMatrixRegularisationString = XMLUtils::getChildValue(node, "ParConversionMatrixRegularisation", false, "Silent");
    parConversionMatrixRegularisation_ = ore::data::parseParConversionMatrixRegularisation(parConversionMatrixRegularisationString);

    DLOG("Get discount curve sensitivity parameters");
    yieldCurveShiftDataFromXML(node, "DiscountCurves", "DiscountCurve", "ccy", discountCurveShiftData_);

    DLOG("Get index curve sensitivity parameters");
    yieldCurveShiftDataFromXML(node, "IndexCurves", "IndexCurve", "index", indexCurveShiftData_);

    DLOG("Get yield curve sensitivity parameters");
    yieldCurveShiftDataFromXML(node, "YieldCurves", "YieldCurve", "name", yieldCurveShiftData_);

    DLOG("Get dividend yield curve sensitivity parameters");
    yieldCurveShiftDataFromXML(node, "DividendYieldCurves", "DividendYieldCurve", "equity", dividendYieldShiftData_);

    DLOG("Get FX spot sensitivity parameters");
    XMLNode* fxSpots = XMLUtils::getChildNode(node, "FxSpots");
    if (fxSpots) {
        for (XMLNode* child = XMLUtils::getChildNode(fxSpots, "FxSpot"); child;
             child = XMLUtils::getNextSibling(child)) {
            string ccypair = XMLUtils::getAttribute(child, "ccypair");
            auto data = QuantLib::ext::make_shared<SpotShiftData>();
            shiftDataFromXML(child, *data);
            fxShiftData_[ccypair] = data;
        }
    }

    DLOG("Get swaption vol sensitivity parameters");
    XMLNode* swaptionVols = XMLUtils::getChildNode(node, "SwaptionVolatilities");
    if (swaptionVols) {
        for (XMLNode* child = XMLUtils::getChildNode(swaptionVols, "SwaptionVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string key = XMLUtils::getAttribute(child, "key");
            if (key.empty()) {
                string ccyAttr = XMLUtils::getAttribute(child, "ccy");
                if (!ccyAttr.empty()) {
                    key = ccyAttr;
                    WLOG("SensitivityData: attribute 'ccy' for SwaptionVolatilities is deprecated, use 'key' instead.");
                }
            }
            auto data = QuantLib::ext::make_shared<GenericYieldVolShiftData>();
            volShiftDataFromXML(child, *data);
            data->shiftTerms = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftTerms", true);
            if (data->shiftStrikes.size() == 0)
                data->shiftStrikes = {0.0};
            swaptionVolShiftData_[key] = data;
        }
    }

    DLOG("Get yield vol sensitivity parameters");
    XMLNode* yieldVols = XMLUtils::getChildNode(node, "YieldVolatilities");
    if (yieldVols) {
        for (XMLNode* child = XMLUtils::getChildNode(yieldVols, "YieldVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string securityId = XMLUtils::getAttribute(child, "name");
            auto data = QuantLib::ext::make_shared<GenericYieldVolShiftData>();
            volShiftDataFromXML(child, *data, false);
            data->shiftTerms = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftTerms", true);
            QL_REQUIRE(data->shiftStrikes.size() == 0 ||
                           (data->shiftStrikes.size() == 1 && close_enough(data->shiftStrikes[0], 0.0)),
                       "no shift strikes (or exactly {0.0}) should be given for yield volatilities");
            data->shiftStrikes = {0.0};
            yieldVolShiftData_[securityId] = data;
        }
    }

    DLOG("Get cap/floor vol sensitivity parameters");
    XMLNode* capVols = XMLUtils::getChildNode(node, "CapFloorVolatilities");
    if (capVols) {
        for (XMLNode* child = XMLUtils::getChildNode(capVols, "CapFloorVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string key = XMLUtils::getAttribute(child, "key");
            if (key.empty()) {
                string ccyAttr = XMLUtils::getAttribute(child, "ccy");
                if (!ccyAttr.empty()) {
                    key = ccyAttr;
                    WLOG("SensitivityData: attribute 'ccy' for CapFloorVolatilities is deprecated, use 'key' instead.");
                }
            }
            auto data = QuantLib::ext::make_shared<CapFloorVolShiftData>();
            volShiftDataFromXML(child, *data);
            data->indexName = XMLUtils::getChildValue(child, "Index", true);
            capFloorVolShiftData_[key] = data;
        }
    }

    DLOG("Get fx vol sensitivity parameters");
    XMLNode* fxVols = XMLUtils::getChildNode(node, "FxVolatilities");
    if (fxVols) {
        for (XMLNode* child = XMLUtils::getChildNode(fxVols, "FxVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string ccypair = XMLUtils::getAttribute(child, "ccypair");
            auto data = QuantLib::ext::make_shared<VolShiftData>();
            volShiftDataFromXML(child, *data);
            fxVolShiftData_[ccypair] = data;
        }
    }

    DLOG("Get credit curve sensitivity parameters");
    XMLNode* creditCurves = XMLUtils::getChildNode(node, "CreditCurves");
    if (creditCurves) {
        for (XMLNode* child = XMLUtils::getChildNode(creditCurves, "CreditCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string name = XMLUtils::getAttribute(child, "name");
            string ccy = XMLUtils::getChildValue(child, "Currency", true);
            creditCcys_[name] = ccy;
            CurveShiftData data;
            curveShiftDataFromXML(child, data, name);
            creditCurveShiftData_[name] = QuantLib::ext::make_shared<CurveShiftData>(data);
        }
    }

    DLOG("Get cds vol sensitivity parameters");
    XMLNode* cdsVols = XMLUtils::getChildNode(node, "CDSVolatilities");
    if (cdsVols) {
        for (XMLNode* child = XMLUtils::getChildNode(cdsVols, "CDSVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string name = XMLUtils::getAttribute(child, "name");
            auto data = QuantLib::ext::make_shared<CdsVolShiftData>();
            shiftDataFromXML(child, *data);
            data->shiftExpiries = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftExpiries", true);
            cdsVolShiftData_[name] = data;
        }
    }

    DLOG("Get Base Correlation sensitivity parameters");
    XMLNode* bcNode = XMLUtils::getChildNode(node, "BaseCorrelations");
    if (bcNode) {
        for (XMLNode* child = XMLUtils::getChildNode(bcNode, "BaseCorrelation"); child;
             child = XMLUtils::getNextSibling(child)) {
            string name = XMLUtils::getAttribute(child, "indexName");
            auto data = QuantLib::ext::make_shared<BaseCorrelationShiftData>();
            shiftDataFromXML(child, *data);
            data->shiftTerms = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftTerms", true);
            data->shiftLossLevels = XMLUtils::getChildrenValuesAsDoublesCompact(child, "ShiftLossLevels", true);
            baseCorrelationShiftData_[name] = data;
        }
    }

    DLOG("Get Equity spot sensitivity parameters");
    XMLNode* equitySpots = XMLUtils::getChildNode(node, "EquitySpots");
    if (equitySpots) {
        for (XMLNode* child = XMLUtils::getChildNode(equitySpots, "EquitySpot"); child;
             child = XMLUtils::getNextSibling(child)) {
            string equity = XMLUtils::getAttribute(child, "equity");
            auto data = QuantLib::ext::make_shared<SpotShiftData>();
            shiftDataFromXML(child, *data);
            equityShiftData_[equity] = data;
        }
    }

    DLOG("Get Equity vol sensitivity parameters");
    XMLNode* equityVols = XMLUtils::getChildNode(node, "EquityVolatilities");
    if (equityVols) {
        for (XMLNode* child = XMLUtils::getChildNode(equityVols, "EquityVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string equity = XMLUtils::getAttribute(child, "equity");
            auto data = QuantLib::ext::make_shared<VolShiftData>();
            volShiftDataFromXML(child, *data);
            equityVolShiftData_[equity] = data;
        }
    }

    DLOG("Get Zero Inflation sensitivity parameters");
    XMLNode* zeroInflation = XMLUtils::getChildNode(node, "ZeroInflationIndexCurves");
    if (zeroInflation) {
        for (XMLNode* child = XMLUtils::getChildNode(zeroInflation, "ZeroInflationIndexCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            CurveShiftData data;
            curveShiftDataFromXML(child, data, index);
            zeroInflationCurveShiftData_[index] = QuantLib::ext::make_shared<CurveShiftData>(data);
        }
    }

    DLOG("Get Yoy Inflation sensitivity parameters");
    XMLNode* yoyInflation = XMLUtils::getChildNode(node, "YYInflationIndexCurves");
    if (yoyInflation) {
        for (XMLNode* child = XMLUtils::getChildNode(yoyInflation, "YYInflationIndexCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            CurveShiftData data;
            curveShiftDataFromXML(child, data, index);
            yoyInflationCurveShiftData_[index] = QuantLib::ext::make_shared<CurveShiftData>(data);
        }
    }

    DLOG("Get yoy inflation cap/floor vol sensitivity parameters");
    XMLNode* yoyCapVols = XMLUtils::getChildNode(node, "YYCapFloorVolatilities");
    if (yoyCapVols) {
        for (XMLNode* child = XMLUtils::getChildNode(yoyCapVols, "YYCapFloorVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            auto data = QuantLib::ext::make_shared<CapFloorVolShiftData>();
            volShiftDataFromXML(child, *data);
            yoyInflationCapFloorVolShiftData_[index] = data;
        }
    }

    DLOG("Get zero inflation cap/floor vol sensitivity parameters");
    XMLNode* zeroCapVols = XMLUtils::getChildNode(node, "CPICapFloorVolatilities");
    if (zeroCapVols) {
        for (XMLNode* child = XMLUtils::getChildNode(zeroCapVols, "CPICapFloorVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            auto data = QuantLib::ext::make_shared<CapFloorVolShiftData>();
            volShiftDataFromXML(child, *data);
            zeroInflationCapFloorVolShiftData_[index] = data;
        }
    }

    DLOG("Get commodity curve sensitivity parameters");
    XMLNode* ccNode = XMLUtils::getChildNode(node, "CommodityCurves");
    if (ccNode) {
        for (XMLNode* child = XMLUtils::getChildNode(ccNode, "CommodityCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string name = XMLUtils::getAttribute(child, "name");
            commodityCurrencies_[name] = XMLUtils::getChildValue(child, "Currency", true);
            CommodityCurveShiftData data;
            curveShiftDataFromXML(child, data, name);
            // Absence of Calendar preserves existing (unbucketed) behaviour and XML round trips.
            if (XMLNode* calNode = XMLUtils::getChildNode(child, "Calendar")) {
                data.fixingCalendar = ore::data::parseCalendar(XMLUtils::getNodeValue(calNode));
                data.fixingConvention =
                    XMLUtils::getChildNode(child, "BusinessDayConvention")
                        ? ore::data::parseBusinessDayConvention(
                              XMLUtils::getChildValue(child, "BusinessDayConvention", true))
                        : Preceding;
            } else {
                // A BusinessDayConvention without a Calendar is ineffective/contradictory configuration
                // and must fail clearly rather than being silently ignored.
                QL_REQUIRE(!XMLUtils::getChildNode(child, "BusinessDayConvention"),
                           "SensitivityScenarioData: commodity curve '"
                               << name << "' configures BusinessDayConvention without a Calendar");
            }
            commodityCurveShiftData_[name] = QuantLib::ext::make_shared<CommodityCurveShiftData>(data);
        }
    }

    DLOG("Get intraday power curve sensitivity parameters");
    XMLNode* ipcNode = XMLUtils::getChildNode(node, "IntradayPowerCurves");
    if (ipcNode) {
        for (XMLNode* child = XMLUtils::getChildNode(ipcNode, "IntradayPowerCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string name = XMLUtils::getAttribute(child, "name");
            IntradayPowerShiftData data;
            intradayPowerShiftDataFromXML(child, data);
            intradayPowerCurveShiftData_[name] = QuantLib::ext::make_shared<IntradayPowerShiftData>(data);
        }
    }

    DLOG("Get commodity volatility sensitivity parameters");
    XMLNode* cvNode = XMLUtils::getChildNode(node, "CommodityVolatilities");
    if (cvNode) {
        for (XMLNode* child = XMLUtils::getChildNode(cvNode, "CommodityVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string name = XMLUtils::getAttribute(child, "name");
            auto data = QuantLib::ext::make_shared<VolShiftData>();
            volShiftDataFromXML(child, *data);
            // If data has one strike and it is 0.0, it needs to be overwritten for commodity volatilities
            // Commodity volatility surface in simulation market is defined in terms of spot moneyness e.g.
            // strike sets like {0.99 * S(0), 1.00 * S(0), 1.01 * S(0)} => we need to define sensitivity
            // data in the same way
            if (data->shiftStrikes.size() == 1 && close_enough(data->shiftStrikes[0], 0.0)) {
                data->shiftStrikes[0] = 1.0;
            }
            commodityVolShiftData_[name] = data;
        }
    }

    DLOG("Get security spread sensitivity parameters");
    XMLNode* securitySpreads = XMLUtils::getChildNode(node, "SecuritySpreads");
    if (securitySpreads) {
        for (XMLNode* child = XMLUtils::getChildNode(securitySpreads, "SecuritySpread"); child;
             child = XMLUtils::getNextSibling(child)) {
            string bond = XMLUtils::getAttribute(child, "security");
            auto data = QuantLib::ext::make_shared<SpotShiftData>();
            shiftDataFromXML(child, *data);
            securityShiftData_[bond] = data;
        }
    }

    DLOG("Get correlation sensitivity parameters");
    XMLNode* correlations = XMLUtils::getChildNode(node, "Correlations");
    if (correlations) {
        for (XMLNode* child = XMLUtils::getChildNode(correlations, "Correlation"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index1 = XMLUtils::getAttribute(child, "index1");
            string index2 = XMLUtils::getAttribute(child, "index2");
            string label = index1 + ":" + index2;
            auto data = QuantLib::ext::make_shared<VolShiftData>();
            volShiftDataFromXML(child, *data);
            correlationShiftData_[label] = data;
        }
    }

    DLOG("Get bond future volatility sensitivity parameters.");
    if (XMLNode* bfvNode = XMLUtils::getChildNode(node, "BondFutureVolatilities")) {
        for (XMLNode* child = XMLUtils::getChildNode(bfvNode, "BondFutureVolatility"); child;
            child = XMLUtils::getNextSibling(child)) {
            string name = XMLUtils::getAttribute(child, "name");
            auto data = ext::make_shared<VolShiftData>();
            volShiftDataFromXML(child, *data);
            bondFutureVolShiftData_[name] = data;
        }
    }

    XMLNode* CGF = XMLUtils::getChildNode(node, "CrossGammaFilter");
    if (CGF) {
        DLOG("Get cross gamma parameters");
        vector<string> filter = XMLUtils::getChildrenValues(node, "CrossGammaFilter", "Pair", true);
        for (Size i = 0; i < filter.size(); ++i) {
            vector<string> tokens;
            boost::split(tokens, filter[i], boost::is_any_of(","));
            QL_REQUIRE(tokens.size() == 2, "expected 2 tokens, found " << tokens.size() << " in " << filter[i]);
            crossGammaFilter_.push_back(pair<string, string>(tokens[0], tokens[1]));
        }
    }

    DLOG("Get compute gamma flag");
    computeGamma_ = XMLUtils::getChildValueAsBool(node, "ComputeGamma", false); // defaults to true
    thetaPeriod_ = ore::data::parsePeriod(XMLUtils::getChildValue(node, "ThetaPeriod", false, "0D"));

    DLOG("Get useSpreadedTermStructures flag");
    if (auto n = XMLUtils::getChildNode(node, "UseSpreadedTermStructures"))
        useSpreadedTermStructures_ = parseBool(XMLUtils::getNodeValue(n));
    else
        useSpreadedTermStructures_ = false;

    if (!parConversion_)
        return;

    node = XMLUtils::locateNode(root, "SensitivityAnalysis");
    XMLUtils::checkNode(node, "SensitivityAnalysis");

    DLOG("Get discount curve parSensitivity parameters");
    if (auto discountCurves = XMLUtils::getChildNode(node, "DiscountCurves"); discountCurves) {
        for (XMLNode* child : XMLUtils::children(discountCurves, "DiscountCurve")) {
            string ccy = XMLUtils::getAttribute(child, "ccy");
            CurveShiftParData data(*discountCurveShiftData_.find(ccy)->second);
            parDataFromXML(child, data);
            updateFutureExpiries(data, ccy);
            discountCurveShiftData_[ccy] = QuantLib::ext::make_shared<CurveShiftParData>(data);
        }
    }

    DLOG("Get index curve parSensitivity parameters");
    if (auto indexCurves = XMLUtils::getChildNode(node, "IndexCurves"); indexCurves) {
        for (XMLNode* child : XMLUtils::children(indexCurves, "IndexCurve")) {
            string index = XMLUtils::getAttribute(child, "index");
            CurveShiftParData data(*indexCurveShiftData_.find(index)->second);
            parDataFromXML(child, data);
            updateFutureExpiries(data, index);
            indexCurveShiftData_[index] = QuantLib::ext::make_shared<CurveShiftParData>(data);
        }
    }

    DLOG("Get yield curve parSensitivity parameters");
    if (auto yieldCurves = XMLUtils::getChildNode(node, "YieldCurves"); yieldCurves) {
        for (XMLNode* child : XMLUtils::children(yieldCurves, "YieldCurve")) {
            string curveName = XMLUtils::getAttribute(child, "name");
            string curveType = XMLUtils::getChildValue(child, "CurveType", false);
            CurveShiftParData data(*yieldCurveShiftData_.find(curveName)->second);
            parDataFromXML(child, data);
            updateFutureExpiries(data, curveName);
            yieldCurveShiftData_[curveName] = QuantLib::ext::make_shared<CurveShiftParData>(data);
        }
    }

    DLOG("Get cap/floor vol par sensitivity parameters");
    capVols = XMLUtils::getChildNode(node, "CapFloorVolatilities");
    if (capVols) {
        for (XMLNode* child = XMLUtils::getChildNode(capVols, "CapFloorVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string key = XMLUtils::getAttribute(child, "key");
            if (key.empty()) {
                string ccyAttr = XMLUtils::getAttribute(child, "ccy");
                if (!ccyAttr.empty()) {
                    key = ccyAttr;
                    WLOG("SensitivityData: attribute 'ccy' for CapFloorVolatilities is deprecated, use 'key' instead.");
                }
            }
            CapFloorVolShiftParData data(*capFloorVolShiftData_.find(key)->second);
            XMLNode* par = XMLUtils::getChildNode(child, "ParConversion");
            if (par) {
                data.discountCurve = XMLUtils::getChildValue(par, "DiscountCurve", false);
                XMLNode* rateComputationNode = XMLUtils::getChildNode(par, "RateComputationPeriod");
                if (rateComputationNode) {
                    data.rateComputationPeriod = ore::data::parsePeriod(XMLUtils::getNodeValue(rateComputationNode));
                }
            }
            capFloorVolShiftData_[key] = QuantLib::ext::make_shared<CapFloorVolShiftParData>(data);
        }
    }

    DLOG("Get credit curve parSensitivity parameters");
    creditCurves = XMLUtils::getChildNode(node, "CreditCurves");
    if (creditCurves) {
        for (XMLNode* child = XMLUtils::getChildNode(creditCurves, "CreditCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string name = XMLUtils::getAttribute(child, "name");
            CurveShiftParData data(*creditCurveShiftData_.find(name)->second);
            parDataFromXML(child, data);
            creditCurveShiftData_[name] = QuantLib::ext::make_shared<CurveShiftParData>(data);
        }
    }

    DLOG("Get Zero Inflation parSensitivity parameters");
    zeroInflation = XMLUtils::getChildNode(node, "ZeroInflationIndexCurves");
    if (zeroInflation) {
        for (XMLNode* child = XMLUtils::getChildNode(zeroInflation, "ZeroInflationIndexCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            CurveShiftParData data(*zeroInflationCurveShiftData_.find(index)->second);
            parDataFromXML(child, data);
            zeroInflationCurveShiftData_[index] = QuantLib::ext::make_shared<CurveShiftParData>(data);
        }
    }

    DLOG("Get Yoy Inflation parSensitivity parameters");
    yoyInflation = XMLUtils::getChildNode(node, "YYInflationIndexCurves");
    if (yoyInflation) {
        for (XMLNode* child = XMLUtils::getChildNode(yoyInflation, "YYInflationIndexCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            CurveShiftParData data(*yoyInflationCurveShiftData_.find(index)->second);
            parDataFromXML(child, data);
            yoyInflationCurveShiftData_[index] = QuantLib::ext::make_shared<CurveShiftParData>(data);
        }
    }

    DLOG("Get Yoy cap/floor vol par sensitivity parameters");
    yoyCapVols = XMLUtils::getChildNode(node, "YYCapFloorVolatilities");
    if (yoyCapVols) {
        for (XMLNode* child = XMLUtils::getChildNode(yoyCapVols, "YYCapFloorVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            CapFloorVolShiftParData data(*yoyInflationCapFloorVolShiftData_.find(index)->second);
            XMLNode* par = XMLUtils::getChildNode(child, "ParConversion");
            // QL_REQUIRE(par, "parData must be provided for YYCapFloorVolatilities");
            if (par) {
                data.parInstruments = XMLUtils::getChildrenValuesAsStrings(par, "Instruments", true);
                data.parInstrumentSingleCurve = XMLUtils::getChildValueAsBool(par, "SingleCurve", true);
                data.discountCurve = XMLUtils::getChildValue(par, "DiscountCurve", false);
                XMLNode* conventionsNode = XMLUtils::getChildNode(par, "Conventions");
                data.parInstrumentConventions =
                    XMLUtils::getChildrenAttributesAndValues(conventionsNode, "Convention", "id", true);
            }
            yoyInflationCapFloorVolShiftData_[index] = QuantLib::ext::make_shared<CapFloorVolShiftParData>(data);
        }
    }
}

XMLNode* SensitivityScenarioData::toXML(XMLDocument& doc) const {

    XMLNode* root = doc.allocNode("SensitivityAnalysis");

    if (parConversionExcludes_.size() > 0) {
        DLOG("toXML for parConversionExcludes");
        vector<string> types;
        for (auto t : parConversionExcludes_)
            types.push_back(to_string(t));
        XMLUtils::addChildren(doc, root, "ParConversionExcludes", "Type", types);
    }

    if (parConversionExcludeFixings_ != ".*") {
        XMLUtils::addChild(doc, root, "ParSensiRemoveFixing", parConversionExcludeFixings_);
    }

    XMLUtils::addChild(doc, root, "ParConversionMatrixRegularisation", ore::data::to_string(parConversionMatrixRegularisation_));

    yieldCurveShiftDataToXML(doc, root, "DiscountCurves", "DiscountCurve", "ccy", discountCurveShiftData_);
    yieldCurveShiftDataToXML(doc, root, "IndexCurves", "IndexCurve", "index", indexCurveShiftData_);
    yieldCurveShiftDataToXML(doc, root, "YieldCurves", "YieldCurve", "name", yieldCurveShiftData_);
    yieldCurveShiftDataToXML(doc, root, "DividendYieldCurves", "DividendYieldCurve", "equity", dividendYieldShiftData_);

    if (!fxShiftData_.empty()) {
        DLOG("toXML for FxSpots");
        XMLNode* parent = XMLUtils::addChild(doc, root, "FxSpots");
        for (const auto& kv : fxShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "FxSpot");
            XMLUtils::addAttribute(doc, node, "ccypair", kv.first);
            shiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!swaptionVolShiftData_.empty()) {
        DLOG("toXML for SwaptionVolatilities");
        XMLNode* parent = XMLUtils::addChild(doc, root, "SwaptionVolatilities");
        for (const auto& kv : swaptionVolShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "SwaptionVolatility");
            XMLUtils::addAttribute(doc, node, "key", kv.first);
            volShiftDataToXML(doc, node, *kv.second);
            XMLUtils::addGenericChildAsList(doc, node, "ShiftTerms", kv.second->shiftTerms);
        }
    }

    if (!yieldVolShiftData_.empty()) {
        DLOG("toXML for YieldVolatilities");
        XMLNode* parent = XMLUtils::addChild(doc, root, "YieldVolatilities");
        for (const auto& kv : yieldVolShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "YieldVolatility");
            XMLUtils::addAttribute(doc, node, "name", kv.first);
            volShiftDataToXML(doc, node, *kv.second);
            XMLUtils::addGenericChildAsList(doc, node, "ShiftTerms", kv.second->shiftTerms);
        }
    }

    if (!capFloorVolShiftData_.empty()) {
        DLOG("toXML for CapFloorVolatilities");
        XMLNode* parent = XMLUtils::addChild(doc, root, "CapFloorVolatilities");
        for (const auto& kv : capFloorVolShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "CapFloorVolatility");
            XMLUtils::addAttribute(doc, node, "key", kv.first);
            volShiftDataToXML(doc, node, *kv.second);
            XMLUtils::addChild(doc, node, "Index", kv.second->indexName);
            XMLUtils::addChild(doc, node, "IsRelative", kv.second->isRelative);
        }
    }

    if (!fxVolShiftData_.empty()) {
        DLOG("toXML for FxVolatilities");
        XMLNode* parent = XMLUtils::addChild(doc, root, "FxVolatilities");
        for (const auto& kv : fxVolShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "FxVolatility");
            XMLUtils::addAttribute(doc, node, "ccypair", kv.first);
            volShiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!creditCurveShiftData_.empty()) {
        DLOG("toXML for CreditCurves");
        XMLNode* parent = XMLUtils::addChild(doc, root, "CreditCurves");
        for (const auto& kv : creditCurveShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "CreditCurve");
            XMLUtils::addAttribute(doc, node, "name", kv.first);
            XMLUtils::addChild(doc, node, "Currency", creditCcys_.find(kv.first)->second);
            curveShiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!cdsVolShiftData_.empty()) {
        DLOG("toXML for CDSVolatilities");
        XMLNode* parent = XMLUtils::addChild(doc, root, "CDSVolatilities");
        for (const auto& kv : cdsVolShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "CDSVolatility");
            XMLUtils::addAttribute(doc, node, "name", kv.first);
            shiftDataToXML(doc, node, *kv.second);
            XMLUtils::addGenericChildAsList(doc, node, "ShiftExpiries", kv.second->shiftExpiries);
        }
    }

    if (!baseCorrelationShiftData_.empty()) {
        DLOG("toXML for BaseCorrelations");
        XMLNode* parent = XMLUtils::addChild(doc, root, "BaseCorrelations");
        for (const auto& kv : baseCorrelationShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "BaseCorrelation");
            XMLUtils::addAttribute(doc, node, "indexName", kv.first);
            shiftDataToXML(doc, node, *kv.second);
            XMLUtils::addGenericChildAsList(doc, node, "ShiftTerms", kv.second->shiftTerms);
            XMLUtils::addChild(doc, node, "ShiftLossLevels", kv.second->shiftLossLevels);
        }
    }

    if (!equityShiftData_.empty()) {
        DLOG("toXML for EquitySpots");
        XMLNode* parent = XMLUtils::addChild(doc, root, "EquitySpots");
        for (const auto& kv : equityShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "EquitySpot");
            XMLUtils::addAttribute(doc, node, "equity", kv.first);
            shiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!equityVolShiftData_.empty()) {
        DLOG("toXML for EquityVolatilities");
        XMLNode* parent = XMLUtils::addChild(doc, root, "EquityVolatilities");
        for (const auto& kv : equityVolShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "EquityVolatility");
            XMLUtils::addAttribute(doc, node, "equity", kv.first);
            volShiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!zeroInflationCurveShiftData_.empty()) {
        DLOG("toXML for ZeroInflationIndexCurves");
        XMLNode* parent = XMLUtils::addChild(doc, root, "ZeroInflationIndexCurves");
        for (const auto& kv : zeroInflationCurveShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "ZeroInflationIndexCurve");
            XMLUtils::addAttribute(doc, node, "index", kv.first);
            curveShiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!yoyInflationCurveShiftData_.empty()) {
        DLOG("toXML for YYInflationIndexCurves");
        XMLNode* parent = XMLUtils::addChild(doc, root, "YYInflationIndexCurves");
        for (const auto& kv : yoyInflationCurveShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "YYInflationIndexCurve");
            XMLUtils::addAttribute(doc, node, "index", kv.first);
            curveShiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!yoyInflationCapFloorVolShiftData_.empty()) {
        DLOG("toXML for YYInflationCapFloorVolatilities");
        XMLNode* parent = XMLUtils::addChild(doc, root, "YYCapFloorVolatilities");
        for (const auto& kv : yoyInflationCapFloorVolShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "YYCapFloorVolatility");
            XMLUtils::addAttribute(doc, node, "index", kv.first);
            volShiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!zeroInflationCapFloorVolShiftData_.empty()) {
        DLOG("toXML for CPIInflationCapFloorVolatilities");
        XMLNode* parent = XMLUtils::addChild(doc, root, "CPICapFloorVolatilities");
        for (const auto& kv : zeroInflationCapFloorVolShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "CPICapFloorVolatility");
            XMLUtils::addAttribute(doc, node, "index", kv.first);
            volShiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!commodityCurveShiftData_.empty()) {
        DLOG("toXML for CommodityCurves");
        XMLNode* parent = XMLUtils::addChild(doc, root, "CommodityCurves");
        for (const auto& kv : commodityCurveShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "CommodityCurve");
            XMLUtils::addAttribute(doc, node, "name", kv.first);
            XMLUtils::addChild(doc, node, "Currency", commodityCurrencies_.find(kv.first)->second);
            curveShiftDataToXML(doc, node, *kv.second);
            // Only emit the fixing convention when a calendar was explicitly configured, so that
            // unchanged sensitivity files round trip without new default elements.
            if (kv.second->fixingCalendar) {
                XMLUtils::addChild(doc, node, "Calendar", to_string(*kv.second->fixingCalendar));
                XMLUtils::addChild(doc, node, "BusinessDayConvention", to_string(kv.second->fixingConvention));
            }
        }
    }

    if (!intradayPowerCurveShiftData_.empty()) {
        DLOG("toXML for IntradayPowerCurves");
        XMLNode* parent = XMLUtils::addChild(doc, root, "IntradayPowerCurves");
        for (const auto& kv : intradayPowerCurveShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "IntradayPowerCurve");
            XMLUtils::addAttribute(doc, node, "name", kv.first);
            intradayPowerShiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!commodityVolShiftData_.empty()) {
        DLOG("toXML for CommodityVolatilities");
        XMLNode* parent = XMLUtils::addChild(doc, root, "CommodityVolatilities");
        for (const auto& kv : commodityVolShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "CommodityVolatility");
            XMLUtils::addAttribute(doc, node, "name", kv.first);
            volShiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!securityShiftData_.empty()) {
        DLOG("toXML for SecuritySpreads");
        XMLNode* parent = XMLUtils::addChild(doc, root, "SecuritySpreads");
        for (const auto& kv : securityShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "SecuritySpread");
            XMLUtils::addAttribute(doc, node, "security", kv.first);
            shiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!correlationShiftData_.empty()) {
        DLOG("toXML for Correlations");
        XMLNode* parent = XMLUtils::addChild(doc, root, "Correlations");
        for (const auto& kv : correlationShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "Correlation");
            string label = kv.first;
            vector<string> tokens = ore::data::getCorrelationTokens(label);
            XMLUtils::addAttribute(doc, node, "index1", tokens[0]);
            XMLUtils::addAttribute(doc, node, "index2", tokens[1]);
            shiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!bondFutureVolShiftData_.empty()) {
        DLOG("toXML for BondFutureVolatilities");
        XMLNode* parent = XMLUtils::addChild(doc, root, "BondFutureVolatilities");
        for (const auto& kv : bondFutureVolShiftData_) {
            XMLNode* node = XMLUtils::addChild(doc, parent, "BondFutureVolatility");
            XMLUtils::addAttribute(doc, node, "name", kv.first);
            volShiftDataToXML(doc, node, *kv.second);
        }
    }

    if (!crossGammaFilter_.empty()) {
        DLOG("toXML for CrossGammaFilter");
        XMLNode* parent = XMLUtils::addChild(doc, root, "CrossGammaFilter");
        for (const auto& crossGamma : crossGammaFilter_) {
            XMLUtils::addChild(doc, parent, "Pair", crossGamma.first + "," + crossGamma.second);
        }
    }

    XMLUtils::addChild(doc, root, "ComputeGamma", computeGamma_);
    if(thetaPeriod_ != Period())
        XMLUtils::addChild(doc, root, "ThetaPeriod", thetaPeriod_);

    XMLUtils::addChild(doc, root, "UseSpreadedTermStructures", useSpreadedTermStructures_);

    // If not par, no more to do
    if (!parConversion_)
        return root;

    // If par, add par nodes where necessary
    XMLNode* discountCurves = XMLUtils::getChildNode(root, "DiscountCurves");
    if (discountCurves) {
        DLOG("toXML for DiscountCurves ParConversion node");
        for (XMLNode* child = XMLUtils::getChildNode(discountCurves, "DiscountCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string ccy = XMLUtils::getAttribute(child, "ccy");
            XMLNode* parNode = parDataToXML(doc, discountCurveShiftData_.find(ccy)->second);
            XMLUtils::appendNode(child, parNode);
        }
    }

    XMLNode* indexCurves = XMLUtils::getChildNode(root, "IndexCurves");
    if (indexCurves) {
        DLOG("toXML for IndexCurves ParConversion node");
        for (XMLNode* child = XMLUtils::getChildNode(indexCurves, "IndexCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            XMLNode* parNode = parDataToXML(doc, indexCurveShiftData_.find(index)->second);
            XMLUtils::appendNode(child, parNode);
        }
    }

    XMLNode* yieldCurves = XMLUtils::getChildNode(root, "YieldCurves");
    if (yieldCurves) {
        DLOG("toXML for YieldCurves ParConversion node");
        for (XMLNode* child = XMLUtils::getChildNode(yieldCurves, "YieldCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string curveName = XMLUtils::getAttribute(child, "name");
            string curveType = XMLUtils::getChildValue(child, "CurveType", false);
            auto data = yieldCurveShiftData_.at(curveName);
            if (data) {
                XMLNode* parNode = parDataToXML(doc, data);
                XMLUtils::appendNode(child, parNode);
            }
        }
    }

    XMLNode* creditCurves = XMLUtils::getChildNode(root, "CreditCurves");
    if (creditCurves) {
        DLOG("toXML for CreditCurves ParConversion node");
        for (XMLNode* child = XMLUtils::getChildNode(creditCurves, "CreditCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string name = XMLUtils::getAttribute(child, "name");
            XMLNode* parNode = parDataToXML(doc, creditCurveShiftData_.find(name)->second);
            XMLUtils::appendNode(child, parNode);
        }
    }

    XMLNode* zeroInflation = XMLUtils::getChildNode(root, "ZeroInflationIndexCurves");
    if (zeroInflation) {
        DLOG("toXML for ZeroInflationIndexCurves ParConversion node");
        for (XMLNode* child = XMLUtils::getChildNode(zeroInflation, "ZeroInflationIndexCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            XMLNode* parNode = parDataToXML(doc, zeroInflationCurveShiftData_.find(index)->second);
            XMLUtils::appendNode(child, parNode);
        }
    }

    XMLNode* yoyInflation = XMLUtils::getChildNode(root, "YYInflationIndexCurves");
    if (yoyInflation) {
        DLOG("toXML for YYInflationIndexCurves ParConversion node");
        for (XMLNode* child = XMLUtils::getChildNode(yoyInflation, "YYInflationIndexCurve"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            XMLNode* parNode = parDataToXML(doc, yoyInflationCurveShiftData_.find(index)->second);
            XMLUtils::appendNode(child, parNode);
        }
    }

    XMLNode* capFloor = XMLUtils::getChildNode(root, "CapFloorVolatilities");
    if (capFloor) {
        DLOG("toXML for CapFloorVolatilities ParConversion node");
        for (XMLNode* child = XMLUtils::getChildNode(capFloor, "CapFloorVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string key = XMLUtils::getAttribute(child, "key");
            auto data =
                QuantLib::ext::dynamic_pointer_cast<CapFloorVolShiftParData>(capFloorVolShiftData_.find(key)->second);
            if (data) {
                XMLNode* parNode = doc.allocNode("ParConversion");
                if (!data->discountCurve.empty())
                    XMLUtils::addChild(doc, parNode, "DiscountCurve", data->discountCurve);
                if (data->rateComputationPeriod.has_value())
                    XMLUtils::addChild(doc, parNode, "RateComputationPeriod", data->rateComputationPeriod.value());
                XMLUtils::appendNode(child, parNode);
            }
        }
    }

    XMLNode* yoyCapFloor = XMLUtils::getChildNode(root, "YYCapFloorVolatilities");
    if (yoyCapFloor) {
        DLOG("toXML for YYCapFloorVolatilities ParConversion node");
        for (XMLNode* child = XMLUtils::getChildNode(yoyCapFloor, "YYCapFloorVolatility"); child;
             child = XMLUtils::getNextSibling(child)) {
            string index = XMLUtils::getAttribute(child, "index");
            auto data = QuantLib::ext::dynamic_pointer_cast<CapFloorVolShiftParData>(
                yoyInflationCapFloorVolShiftData_.find(index)->second);
            if (data) {
                XMLNode* parNode = doc.allocNode("ParConversion");
                XMLUtils::addGenericChildAsList(doc, parNode, "Instruments", data->parInstruments);
                XMLUtils::addChild(doc, parNode, "SingleCurve", data->parInstrumentSingleCurve);
                if (!data->discountCurve.empty())
                    XMLUtils::addChild(doc, parNode, "DiscountCurve", data->discountCurve);
                XMLUtils::appendNode(child, parNode);
                XMLNode* conventionsNode = XMLUtils::addChild(doc, parNode, "Conventions");
                for (const auto& kv : data->parInstrumentConventions) {
                    XMLNode* conventionNode = doc.allocNode("Convention", kv.second);
                    XMLUtils::addAttribute(doc, conventionNode, "id", kv.first);
                    XMLUtils::appendNode(conventionsNode, conventionNode);
                }
            }
        }
    }

    return root;
}

string SensitivityScenarioData::getIndexCurrency(string indexName) {
    vector<string> tokens;
    boost::split(tokens, indexName, boost::is_any_of("-"));
    QL_REQUIRE(tokens.size() > 1, "expected 2 or 3 tokens, found " << tokens.size() << " in " << indexName);
    return tokens[0];
}

void SensitivityScenarioData::parDataFromXML(XMLNode* child, CurveShiftParData& data) {
    XMLNode* par = XMLUtils::getChildNode(child, "ParConversion");
    // QL_REQUIRE(par, "parData must be provided for parConversion");
    if (par) {
        data.parInstruments = XMLUtils::getChildrenValuesAsStrings(par, "Instruments", true);
        data.parInstrumentSingleCurve = XMLUtils::getChildValueAsBool(par, "SingleCurve", true);
        data.discountCurve = XMLUtils::getChildValue(par, "DiscountCurve", false);
        data.otherCurrency = XMLUtils::getChildValue(par, "OtherCurrency", false);
        XMLNode* conventionsNode = XMLUtils::getChildNode(par, "Conventions");
        data.parInstrumentConventions =
            XMLUtils::getChildrenAttributesAndValues(conventionsNode, "Convention", "id", true);
    }
}

XMLNode* SensitivityScenarioData::parDataToXML(XMLDocument& doc,
                                               const QuantLib::ext::shared_ptr<CurveShiftData>& csd) const {

    // Check that we have a CurveShiftParData node
    auto data = QuantLib::ext::dynamic_pointer_cast<CurveShiftParData>(csd);

    XMLNode* parNode = doc.allocNode("ParConversion");

    if (!data)
        return parNode;

    XMLUtils::addGenericChildAsList(doc, parNode, "Instruments", data->parInstruments);
    XMLUtils::addChild(doc, parNode, "SingleCurve", data->parInstrumentSingleCurve);
    if (!data->discountCurve.empty())
        XMLUtils::addChild(doc, parNode, "DiscountCurve", data->discountCurve);
    if (!data->otherCurrency.empty())
        XMLUtils::addChild(doc, parNode, "OtherCurrency", data->otherCurrency);
    XMLNode* conventionsNode = XMLUtils::addChild(doc, parNode, "Conventions");
    for (const auto& kv : data->parInstrumentConventions) {
        XMLNode* conventionNode = doc.allocNode("Convention", kv.second);
        XMLUtils::addAttribute(doc, conventionNode, "id", kv.first);
        XMLUtils::appendNode(conventionsNode, conventionNode);
    }

    return parNode;
}

namespace {
void extractKeysFromShiftData(const ShiftData& d, std::set<string>& pids) {
    for (auto const& [k, _] : d.keyedShiftType)
        pids.insert(k);
    for (auto const& [k, _] : d.keyedShiftSize)
        pids.insert(k);
    for (auto const& [k, _] : d.keyedShiftScheme)
        pids.insert(k);
}
} // namespace

std::set<std::string> getShiftSpecKeys(const SensitivityScenarioData& d) {
    std::set<std::string> pids;
    for (auto const& [_, v] : d.discountCurveShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.indexCurveShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.fxShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.capFloorVolShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.swaptionVolShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.yieldVolShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.fxVolShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.cdsVolShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.baseCorrelationShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.zeroInflationCurveShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.yoyInflationCapFloorVolShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.yoyInflationCapFloorVolShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.zeroInflationCapFloorVolShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.creditCurveShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.equityShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.equityVolShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.dividendYieldShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.commodityCurveShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.intradayPowerCurveShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.commodityVolShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.correlationShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.securityShiftData())
        extractKeysFromShiftData(*v, pids);
    for (auto const& [_, v] : d.bondFutureVolShiftData())
        extractKeysFromShiftData(*v, pids);
    return pids;
}

} // namespace analytics
} // namespace ore
