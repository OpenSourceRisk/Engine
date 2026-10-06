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

#include <orea/scenario/scenariodatautilities.hpp>
#include <ored/utilities/log.hpp>

using ore::data::XMLDocument;
using ore::data::XMLNode;
using ore::data::XMLUtils;
using std::map;
using std::set;
using std::string;

namespace ore {
namespace analytics {

bool isValidLinkedCurveType(const string& type) {

    static const set<string> validTypes{
        "DiscountCurve",
        "IndexCurve",
        "YieldCurve",
        "DividendYieldCurve"
    };

    return validTypes.contains(type);
}

void populateLinkedCurves(XMLNode* node, const string& key, set<LinkedCurveId>& linkedCurves,
    map<LinkedCurveId, LinkedCurveId>& linkedCurveToParentCurve) {

    // Read in the linked curve if any.
    XMLNode* linkedCurvesNode = XMLUtils::getChildNode(node, "LinkedCurves");
    if (!linkedCurvesNode)
        return;

    string nodeName = XMLUtils::getNodeName(node);
    for (XMLNode* linkedCurveNode : XMLUtils::children(linkedCurvesNode, "LinkedCurve")) {

        QL_REQUIRE(XMLUtils::hasAttribute(linkedCurveNode, "type"), "LinkedCurve node in " << nodeName << " "
            << key << " is missing the 'type' attribute.");
        string type = XMLUtils::getAttribute(linkedCurveNode, "type");
        QL_REQUIRE(isValidLinkedCurveType(type), "LinkedCurve node in " << nodeName << " " << key
            << " has an invalid 'type' attribute.");

        QL_REQUIRE(XMLUtils::hasAttribute(linkedCurveNode, "identifier"), "LinkedCurve node in " << nodeName << " "
            << key << " is missing the 'identifier' attribute.");
        string id = XMLUtils::getAttribute(linkedCurveNode, "identifier");
        QL_REQUIRE(!id.empty(), "LinkedCurve node in " << nodeName << " " << key
            << " has an empty 'identifier' attribute.");

        LinkedCurveId parentCurveId{ nodeName, key };
        LinkedCurveId curveId{ type, id };
        QL_REQUIRE(curveId != parentCurveId, "LinkedCurve node in " << nodeName << " "
            << key << " is pointing at itself.");
        if (auto it = linkedCurveToParentCurve.find(curveId); it != linkedCurveToParentCurve.end()) {
            if (parentCurveId != it->second) {
                WLOG("Could not add linked curve (" << type << ", " << id << ") for (" << nodeName << ", " << key
                    << ") because it was linked to (" << it->second.first << ", " << it->second.second << ")");
            }
        } else {
            linkedCurves.insert(curveId);
            linkedCurveToParentCurve.emplace(curveId, LinkedCurveId{ nodeName, key });
        }
    }
}

void linkedCurvesToXml(XMLDocument& doc, XMLNode* node, const set<LinkedCurveId>& linkedCurves) {

    if (linkedCurves.empty())
        return;

    XMLNode* linkedCurvesNode = XMLUtils::addChild(doc, node, "LinkedCurves");
    for (const auto& [type, id] : linkedCurves) {
        XMLNode* linkedCurveNode = XMLUtils::addChild(doc, linkedCurvesNode, "LinkedCurve");
        XMLUtils::addAttribute(doc, linkedCurveNode, "type", type);
        XMLUtils::addAttribute(doc, linkedCurveNode, "identifier", id);
    }
}

} // namespace analytics
} // namespace ore
