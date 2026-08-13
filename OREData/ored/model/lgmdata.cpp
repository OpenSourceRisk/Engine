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

#include <ored/model/lgmdata.hpp>
#include <ored/model/modelparameter.hpp>
#include <ored/utilities/correlationmatrix.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/parsers.hpp>
#include <ored/utilities/to_string.hpp>

#include <qle/models/fxbsconstantparametrization.hpp>
#include <qle/models/fxbspiecewiseconstantparametrization.hpp>
#include <qle/models/fxeqoptionhelper.hpp>
#include <qle/models/irlgm1fconstantparametrization.hpp>
#include <qle/models/irlgm1fpiecewiseconstanthullwhiteadaptor.hpp>
#include <qle/models/irlgm1fpiecewiseconstantparametrization.hpp>
#include <qle/models/irlgm1fpiecewiselinearparametrization.hpp>
#include <qle/pricingengines/analyticcclgmfxoptionengine.hpp>
#include <qle/pricingengines/analyticlgmswaptionengine.hpp>

#include <ql/math/optimization/levenbergmarquardt.hpp>
#include <ql/models/shortrate/calibrationhelpers/swaptionhelper.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/utilities/dataformatters.hpp>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/lexical_cast.hpp>

namespace ore {
namespace data {

LgmData::ReversionType parseReversionType(const string& s) {
    if (boost::algorithm::to_upper_copy(s) == "HULLWHITE")
        return LgmData::ReversionType::HullWhite;
    else if (boost::algorithm::to_upper_copy(s) == "HAGAN")
        return LgmData::ReversionType::Hagan;
    else
        QL_FAIL("Reversion type " << s << " not recognized");
}

std::ostream& operator<<(std::ostream& oss, const LgmData::ReversionType& type) {
    if (type == LgmData::ReversionType::HullWhite)
        oss << "HullWhite";
    else if (type == LgmData::ReversionType::Hagan)
        oss << "Hagan";
    else
        QL_FAIL("Reversion type not covered");
    return oss;
}

LgmData::VolatilityType parseVolatilityType(const string& s) {
    if (boost::algorithm::to_upper_copy(s) == "HULLWHITE")
        return LgmData::VolatilityType::HullWhite;
    else if (boost::algorithm::to_upper_copy(s) == "HAGAN")
        return LgmData::VolatilityType::Hagan;
    else
        QL_FAIL("Volatility type " << s << " not recognized");
}

std::ostream& operator<<(std::ostream& oss, const LgmData::VolatilityType& type) {
    if (type == LgmData::VolatilityType::HullWhite)
        oss << "HullWhite";
    else if (type == LgmData::VolatilityType::Hagan)
        oss << "Hagan";
    else
        QL_FAIL("Volatility type not covered");
    return oss;
}

QuantExt::AnalyticLgmSwaptionEngine::FloatSpreadMapping parseFloatSpreadMapping(const string& s) {
    if (boost::algorithm::to_upper_copy(s) == "NEXTCOUPON")
        return QuantExt::AnalyticLgmSwaptionEngine::FloatSpreadMapping::nextCoupon;
    else if (boost::algorithm::to_upper_copy(s) == "PRORATA")
        return QuantExt::AnalyticLgmSwaptionEngine::FloatSpreadMapping::proRata;
    else if (boost::algorithm::to_upper_copy(s) == "SIMPLE")
        return QuantExt::AnalyticLgmSwaptionEngine::FloatSpreadMapping::simple;
    else
        QL_FAIL("FloatSpreadMapping '" << s << "' not recognized");
}

void LgmData::reset() {
    IrModelData::reset();
    hTimes_.clear();
    hValues_.clear();
    aTimes_.clear();
    aValues_.clear();
    optionExpiries_.clear();
    optionTerms_.clear();
    optionStrikes_.clear();
    revType_ = ReversionType::HullWhite;
    volType_ = VolatilityType::HullWhite;
    calibrateH_ = false;
    hType_ = ParamType::Constant;
    calibrateA_ = false;
    aType_ = ParamType::Constant;
    parameterTransformation_ = LgmReversionTransformation();
}

void LgmData::fromXML(XMLNode* node) {
    IrModelData::fromXML(node);

    XMLNode* volNode = XMLUtils::getChildNode(node, "Volatility");

    calibrateA_ = XMLUtils::getChildValueAsBool(volNode, "Calibrate", true);
    DLOG("LGM Volatility calibrate = " << calibrateA_);

    std::string volTypeString = XMLUtils::getChildValue(volNode, "VolatilityType", true);
    volType_ = parseVolatilityType(volTypeString);
    DLOG("LGM Volatility type = " << volTypeString);

    std::string alphaTypeString = XMLUtils::getChildValue(volNode, "ParamType", true);
    aType_ = parseParamType(alphaTypeString);
    DLOG("LGM Volatility param type = " << alphaTypeString);

    aTimes_ = XMLUtils::getChildrenValuesAsDoublesCompact(volNode, "TimeGrid", true);
    DLOG("LGM Volatility time grid size = " << aTimes_.size());

    aValues_ = XMLUtils::getChildrenValuesAsDoublesCompact(volNode, "InitialValue", true);
    DLOG("LGM Volatility initial values size = " << aValues_.size());

    // Reversion config

    XMLNode* revNode = XMLUtils::getChildNode(node, "Reversion");

    calibrateH_ = XMLUtils::getChildValueAsBool(revNode, "Calibrate", true);
    DLOG("LGM Reversion calibrate = " << calibrateH_);

    std::string revTypeString = XMLUtils::getChildValue(revNode, "ReversionType", true);
    revType_ = parseReversionType(revTypeString);
    DLOG("LGM Reversion type = " << revTypeString);

    std::string hTypeString = XMLUtils::getChildValue(revNode, "ParamType", true);
    hType_ = parseParamType(hTypeString);
    DLOG("LGM Reversion parameter type = " << hTypeString);

    hTimes_ = XMLUtils::getChildrenValuesAsDoublesCompact(revNode, "TimeGrid", true);
    DLOG("LGM Reversion time grid size = " << hTimes_.size());

    hValues_ = XMLUtils::getChildrenValuesAsDoublesCompact(revNode, "InitialValue", true);
    DLOG("LGM Reversion initial values size = " << hValues_.size());

    if(auto p = XMLUtils::getChildNode(node, "ParameterTransformation"))
        parameterTransformation_.fromXML(p);

    floatSpreadMapping_ =
        parseFloatSpreadMapping(XMLUtils::getChildValue(node, "FloatSpreadMapping", false, "proRata"));

    DLOG("LgmData done");
}

XMLNode* LgmData::toXML(XMLDocument& doc) const {

    XMLNode* lgmNode = IrModelData::toXML(doc);

    // volatility
    XMLNode* volatilityNode = XMLUtils::addChild(doc, lgmNode, "Volatility");
    XMLUtils::addChild(doc, volatilityNode, "Calibrate", calibrateA_);

    XMLNode* volatilityTypeNode = doc.allocNode("VolatilityType", to_string(volType_));
    XMLUtils::appendNode(volatilityNode, volatilityTypeNode);

    XMLUtils::addGenericChild(doc, volatilityNode, "ParamType", aType_);
    XMLUtils::addGenericChildAsList(doc, volatilityNode, "TimeGrid", aTimes_);
    XMLUtils::addGenericChildAsList(doc, volatilityNode, "InitialValue", aValues_);

    // reversion
    XMLNode* reversionNode = XMLUtils::addChild(doc, lgmNode, "Reversion");
    XMLUtils::addChild(doc, reversionNode, "Calibrate", calibrateH_);

    XMLNode* reversionTypeNode = doc.allocNode("ReversionType", to_string(revType_));
    XMLUtils::appendNode(reversionNode, reversionTypeNode);

    XMLUtils::addGenericChild(doc, reversionNode, "ParamType", hType_);
    XMLUtils::addGenericChildAsList(doc, reversionNode, "TimeGrid", hTimes_);
    XMLUtils::addGenericChildAsList(doc, reversionNode, "InitialValue", hValues_);

    // parameter transformation
    XMLUtils::addChild(doc, parameterTransformation_.toXML(doc), "ParameterTransformation");

    XMLUtils::addChild(doc, lgmNode, "FloatSpreadMapping", to_string(floatSpreadMapping_));

    return lgmNode;
}

ReversionParameter LgmData::reversionParameter() const {
    return ReversionParameter(revType_, calibrateH_, hType_, hTimes_, hValues_);
}

VolatilityParameter LgmData::volatilityParameter() const {
    return VolatilityParameter(volType_, calibrateA_, aType_, aTimes_, aValues_);
}

LgmReversionTransformation::LgmReversionTransformation() : horizon_(0.0), scaling_(1.0) {}

LgmReversionTransformation::LgmReversionTransformation(Time horizon, Real scaling)
    : horizon_(horizon), scaling_(scaling) {}

Time LgmReversionTransformation::horizon() const { return horizon_; }

Real LgmReversionTransformation::scaling() const { return scaling_; }

void LgmReversionTransformation::setHorizon(const Real v) { horizon_ = v; }

void LgmReversionTransformation::setScaling(const Real v) { scaling_ = v; }

void LgmReversionTransformation::fromXML(XMLNode* node) {
    XMLUtils::checkNode(node, "ParameterTransformation");
    horizon_ = XMLUtils::getChildValueAsDouble(node, "ShiftHorizon", true);
    scaling_ = XMLUtils::getChildValueAsDouble(node, "Scaling", true);
}

XMLNode* LgmReversionTransformation::toXML(XMLDocument& doc) const {
    XMLNode* node = doc.allocNode("ParameterTransformation");
    XMLUtils::addChild(doc, node, "ShiftHorizon", horizon_);
    XMLUtils::addChild(doc, node, "Scaling", scaling_);
    return node;
}

} // namespace data
} // namespace ore

