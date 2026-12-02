/*
 Copyright (C) 2026 AcadiaSoft, Inc.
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

#include <ored/model/fxhestondata.hpp>

namespace ore {
namespace data {

void FxHestonData::fromXML(XMLNode* node) {
    FxData::fromXML(node);
    calibrationMoneyness_ = XMLUtils::getChildValue(node, "CalibrationMoneyness");
    calibrationGrid_ = XMLUtils::getChildValue(node, "CalibrationGrid");
    calibrationMethod_ = XMLUtils::getChildValue(node, "CalibrationMethod");
    initialValues_ = XMLUtils::getChildValue(node, "InitialValues");
    fixedValues_ = XMLUtils::getChildValue(node, "FixedValues");
}

XMLNode* FxHestonData::toXML(XMLDocument& doc) const {
    XMLNode* baseNode = FxData::toXML(doc);
    XMLUtils::addGenericChild(doc, baseNode, "CalibrationMoneyness", calibrationMoneyness_);
    XMLUtils::addGenericChild(doc, baseNode, "CalibrationGrid", calibrationGrid_);
    XMLUtils::addGenericChild(doc, baseNode, "CalibrationMethod", calibrationMethod_);
    XMLUtils::addGenericChild(doc, baseNode, "InitialValues", initialValues_);
    XMLUtils::addGenericChild(doc, baseNode, "FixedValues", fixedValues_);
    return baseNode;
}

QuantLib::ext::shared_ptr<FxData> FxHestonData::clone(std::string foreignCcy) const {
    return QuantLib::ext::make_shared<FxHestonData>(std::move(foreignCcy), domesticCcy_, calibrationMoneyness_,
                                                    calibrationGrid_, calibrationMethod_, initialValues_, fixedValues_,
                                                    genericMcEngineSamples_, genericMcEngineTimeStepsPerYear_);
}

} // namespace data
} // namespace ore
