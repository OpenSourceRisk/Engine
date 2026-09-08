/*
 Copyright (C) 2026 Quaternion Risk Management Ltd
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

#include <ored/model/fxdata.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/parsers.hpp>

namespace ore {
namespace data {

void FxData::fromXML(XMLNode* node) {
    XMLUtils::checkNode(node, name_);
    foreignCcy_ = XMLUtils::getAttribute(node, "foreignCcy");
    domesticCcy_ = XMLUtils::getChildValue(node, "DomesticCcy", true);
    genericMcEngineSamples_ = XMLUtils::getChildValueAsInt(node, "GenericMcEngineSamples", false, 8192);
    genericMcEngineTimeStepsPerYear_ = XMLUtils::getChildValueAsInt(node, "GenericMcEngineTimeStepsPerYear", false, 24);
    DLOG("foreignCcy = " << foreignCcy_ << ", domesticCcy = " << domesticCcy_);
}

XMLNode* FxData::toXML(XMLDocument& doc) const {
    XMLNode* baseNode = doc.allocNode(name_);
    XMLUtils::addAttribute(doc, baseNode, "foreignCcy", foreignCcy_);
    XMLUtils::addChild(doc, baseNode, "DomesticCcy", domesticCcy_);
    XMLUtils::addChild(doc, baseNode, "GenericMcEngineSamples", static_cast<int>(genericMcEngineSamples_));
    XMLUtils::addChild(doc, baseNode, "GenericMcEngineTimeStepsPerYear",
                       static_cast<int>(genericMcEngineTimeStepsPerYear_));
    return baseNode;
}

} // namespace data
} // namespace ore
