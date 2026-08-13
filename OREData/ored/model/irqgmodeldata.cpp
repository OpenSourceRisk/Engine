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

#include <ored/model/irqgmodeldata.hpp>

#include <ored/utilities/log.hpp>

namespace ore {
namespace data {

void QGModelData::reset() {
    HwModelData::reset();
    sigma1Times_.clear();
    sigma1Values_.clear();
    kappa1Times_.clear();
    kappa1Values_.clear();
    etaTimes_.clear();
    etaValues_.clear();
    omegaTimes_.clear();
    omegaValues_.clear();
    calibrateKappa1_ = false;
    kappa1Type_ = ParamType::Constant;
    calibrateSigma1_ = false;
    sigma1Type_ = ParamType::Constant;
    calibratePcaSigma0_ = false;
    pcaSigma0Type_ = ParamType::Constant;
    calibrateEta_ = false;
    etaType_ = ParamType::Constant;
    calibrateOmega_ = false;
    omegaType_ = ParamType::Constant;
}

void QGModelData::fromXML(XMLNode* node) {

    HwModelData::fromXML(node);

    qualifier_ = XMLUtils::getAttribute(node, "key");
    if (qualifier_.empty()) {
        std::string ccy = XMLUtils::getAttribute(node, "ccy");
        if (!ccy.empty()) {
            qualifier_ = ccy;
            WLOG("QGModelData: attribute ccy is deprecated, use key instead.");
        }
    }
    DLOG("QGModelData with attribute (key) = " << qualifier_);

    // kappa1

    if (XMLNode* reversionNode = XMLUtils::getChildNode(node, "Reversion1")) {
        calibrateKappa1_ = XMLUtils::getChildValueAsBool(reversionNode, "Calibrate", true);
        kappa1Type_ = parseParamType(XMLUtils::getChildValue(reversionNode, "ParamType", true));
        kappa1Times_ = XMLUtils::getChildrenValuesAsDoublesCompact(reversionNode, "TimeGrid", true);
        kappa1Values_ = XMLUtils::getChildrenValuesAsDoublesCompact(reversionNode, "InitialValue", true);
    }

    // sigma1

    if (XMLNode* volatilityNode = XMLUtils::getChildNode(node, "Volatility1")) {
        calibrateSigma1_ = XMLUtils::getChildValueAsBool(volatilityNode, "Calibrate", true);
        sigma1Type_ = parseParamType(XMLUtils::getChildValue(volatilityNode, "ParamType", true));
        sigma1Times_ = XMLUtils::getChildrenValuesAsDoublesCompact(volatilityNode, "TimeGrid", true);
        sigma1Values_ = XMLUtils::getChildrenValuesAsDoublesCompact(volatilityNode, "InitialValue", true);
    }

    // eta

    if (XMLNode* etaNode = XMLUtils::getChildNode(node, "Eta")) {
        calibrateEta_ = XMLUtils::getChildValueAsBool(etaNode, "Calibrate", true);
        etaType_ = parseParamType(XMLUtils::getChildValue(etaNode, "ParamType", true));
        etaTimes_ = XMLUtils::getChildrenValuesAsDoublesCompact(etaNode, "TimeGrid", true);
        etaValues_ = XMLUtils::getChildrenValuesAsDoublesCompact(etaNode, "InitialValue", true);
    }

    // omega

    if (XMLNode* omegaNode = XMLUtils::getChildNode(node, "Omega")) {
        calibrateOmega_ = XMLUtils::getChildValueAsBool(omegaNode, "Calibrate", true);
        omegaType_ = parseParamType(XMLUtils::getChildValue(omegaNode, "ParamType", true));
        omegaTimes_ = XMLUtils::getChildrenValuesAsDoublesCompact(omegaNode, "TimeGrid", true);
        omegaValues_ = XMLUtils::getChildrenValuesAsDoublesCompact(omegaNode, "InitialValue", true);
    }

    // numerical parameters

    tStepSize_ = XMLUtils::getChildValueAsDouble(node, "TStepSize", false, 0.04);
    odeEps_ = XMLUtils::getChildValueAsDouble(node, "OdeEps", false, 1E-6);
    odeH1_ = XMLUtils::getChildValueAsDouble(node, "OdeH1", false, 1E-4);
    odeHMin_ = XMLUtils::getChildValueAsDouble(node, "OdeHMin", false, 0.0);
    swaptionEngineMcSamples_ = XMLUtils::getChildValueAsInt(node, "SwaptionEngineMcSamples", false, 1 << 13);
}

XMLNode* QGModelData::toXML(XMLDocument& doc) const {

    XMLNode* node = HwModelData::toXML(doc);

    {
        XMLNode* node1 = XMLUtils::addChild(doc, node, "Reversion1");
        XMLUtils::addChild(doc, node1, "Calibrate", calibrateKappa1_);
        XMLUtils::addGenericChild(doc, node1, "ParamType", kappa1Type_);
        XMLUtils::addGenericChildAsList(doc, node1, "TimeGrid", kappa1Times_);
        XMLUtils::addGenericChildAsList(doc, node1, "InitialValue", kappa1Values_);
    }

    {
        XMLNode* node1 = XMLUtils::addChild(doc, node, "Volatility1");
        XMLUtils::addChild(doc, node1, "Calibrate", calibrateSigma1_);
        XMLUtils::addGenericChild(doc, node1, "ParamType", sigma1Type_);
        XMLUtils::addGenericChildAsList(doc, node1, "TimeGrid", sigma1Times_);
        XMLUtils::addGenericChildAsList(doc, node1, "InitialValue", sigma1Values_);
    }

    {
        XMLNode* node1 = XMLUtils::addChild(doc, node, "Eta");
        XMLUtils::addChild(doc, node1, "Calibrate", calibrateEta_);
        XMLUtils::addGenericChild(doc, node1, "ParamType", etaType_);
        XMLUtils::addGenericChildAsList(doc, node1, "TimeGrid", etaTimes_);
        XMLUtils::addGenericChildAsList(doc, node1, "InitialValue", etaValues_);
    }

    {
        XMLNode* node1 = XMLUtils::addChild(doc, node, "Omega");
        XMLUtils::addChild(doc, node1, "Calibrate", calibrateOmega_);
        XMLUtils::addGenericChild(doc, node1, "ParamType", omegaType_);
        XMLUtils::addGenericChildAsList(doc, node1, "TimeGrid", omegaTimes_);
        XMLUtils::addGenericChildAsList(doc, node1, "InitialValue", omegaValues_);
    }

    XMLUtils::addChild(doc, node, "TStepSize", tStepSize_);
    XMLUtils::addChild(doc, node, "OdeEps", odeEps_);
    XMLUtils::addChild(doc, node, "OdeH1", odeH1_);
    XMLUtils::addChild(doc, node, "OdeHMin", odeHMin_);
    XMLUtils::addChild(doc, node, "SwaptionEngineMcSamples", static_cast<int>(swaptionEngineMcSamples_));

    return node;
}

} // namespace data
} // namespace ore
