/*
 Copyright (C) 2024 Quaternion Risk Management Ltd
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

#include <ored/configuration/parametricsmileconfiguration.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/to_string.hpp>

using namespace QuantLib;

namespace ore {
namespace data {

void ParametricSmileConfiguration::Parameter::fromXML(XMLNode* node) {
    XMLUtils::checkNode(node, "Parameter");
    name = XMLUtils::getChildValue(node, "Name", true);
    // InitialValue is optional: if absent the parameter uses the model-implied default (Null<Real>()).
    if (XMLUtils::getChildNode(node, "InitialValue"))
        initialValue = parseListOfValues<Real>(XMLUtils::getChildValue(node, "InitialValue", true), parseReal);
    else
        initialValue = {Null<Real>()};
    if (auto n = XMLUtils::getChildNode(node, "IsFixed")) {
        WLOG("parametric smile configuration: the usage of IsFixed = true, false is deprecated, use Calibration = "
             "Fixed, Calibrated, Implied.");
        calibration = parseBool(XMLUtils::getNodeValue(n))
                          ? QuantExt::ParametricVolatility::ParameterCalibration::Fixed
                          : QuantExt::ParametricVolatility::ParameterCalibration::Calibrated;
    } else {
        calibration =
            QuantExt::parseParametricSmileParameterCalibration(XMLUtils::getChildValue(node, "Calibration", true));
    }
}

XMLNode* ParametricSmileConfiguration::Parameter::toXML(XMLDocument& doc) const {
    XMLNode* n = doc.allocNode("Parameter");
    XMLUtils::addChild(doc, n, "Name", name);
    // Only serialise InitialValue if it contains non-null entries.
    bool hasNonNull = false;
    for (auto v : initialValue)
        if (v != Null<Real>()) { hasNonNull = true; break; }
    if (hasNonNull)
        XMLUtils::addChild(doc, n, "InitialValue", initialValue);
    XMLUtils::addChild(doc, n, "Calibration", ore::data::to_string(calibration));
    return n;
}

void ParametricSmileConfiguration::Calibration::fromXML(XMLNode* node) {
    XMLUtils::checkNode(node, "Calibration");
    maxCalibrationAttempts = parseInteger(XMLUtils::getChildValue(node, "MaxCalibrationAttempts", true));
    exitEarlyErrorThreshold = parseReal(XMLUtils::getChildValue(node, "ExitEarlyErrorThreshold", true));
    maxAcceptableError = parseReal(XMLUtils::getChildValue(node, "MaxAcceptableError", true));
}

XMLNode* ParametricSmileConfiguration::Calibration::toXML(XMLDocument& doc) const {
    XMLNode* n = doc.allocNode("Calibration");
    XMLUtils::addChild(doc, n, "MaxCalibrationAttempts", (Integer)maxCalibrationAttempts);
    XMLUtils::addChild(doc, n, "ExitEarlyErrorThreshold", exitEarlyErrorThreshold);
    XMLUtils::addChild(doc, n, "MaxAcceptableError", maxAcceptableError);
    return n;
}

void ParametricSmileConfiguration::ResidualCorrection::fromXML(XMLNode* node) {
    XMLUtils::checkNode(node, "ResidualCorrection");
    dimension = QuantExt::parseParametricVolResidualCorrectionDimension(
        XMLUtils::getChildValue(node, "Dimension", true));
}

QuantExt::ParametricVolatility::ResidualCorrection ParametricSmileConfiguration::ResidualCorrection::convert() const {
    QuantExt::ParametricVolatility::ResidualCorrection rc;
    rc.dimension = dimension;
    return rc;
}

XMLNode* ParametricSmileConfiguration::ResidualCorrection::toXML(XMLDocument& doc) const {
    XMLNode* n = doc.allocNode("ResidualCorrection");
    XMLUtils::addChild(doc, n, "Dimension", ore::data::to_string(dimension));
    return n;
}

ParametricSmileConfiguration::ParametricSmileConfiguration(std::vector<Parameter> parameters, Calibration calibration)
    : parameters_(std::move(parameters)), calibration_(std::move(calibration)) {}

void ParametricSmileConfiguration::fromXML(XMLNode* node) {

    XMLUtils::checkNode(node, "ParametricSmileConfiguration");

    parameters_.clear();

    if (XMLNode* n = XMLUtils::getChildNode(node, "Parameters")) {
        for (auto m : XMLUtils::getChildrenNodes(n, "Parameter")) {
            ParametricSmileConfiguration::Parameter p;
            p.fromXML(m);
            parameters_.push_back(p);
        }
    }

    if (XMLNode* n = XMLUtils::getChildNode(node, "Calibration")) {
        calibration_.fromXML(n);
    }

    if (XMLNode* n = XMLUtils::getChildNode(node, "ResidualCorrection")) {
        residualCorrection_ = ResidualCorrection{};
        residualCorrection_->fromXML(n);
    }
}

XMLNode* ParametricSmileConfiguration::toXML(XMLDocument& doc) const {

    XMLNode* node = doc.allocNode("ParametricSmileConfiguration");

    XMLNode* m = XMLUtils::addChild(doc, node, "Parameters");
    for (auto const& p : parameters_) {
        XMLUtils::appendNode(m, p.toXML(doc));
    }

    XMLUtils::appendNode(node, calibration_.toXML(doc));

    if (residualCorrection_) {
        XMLNode* rcNode = residualCorrection_->toXML(doc);
        XMLUtils::appendNode(node, rcNode);
    }

    return node;
}

const ParametricSmileConfiguration::Parameter& ParametricSmileConfiguration::parameter(const std::string& name) const {
    auto p =
        std::find_if(parameters_.begin(), parameters_.end(), [&name](const Parameter& p) { return p.name == name; });
    QL_REQUIRE(p != parameters_.end(), "ParametricSmileConfiguration: parameter '" << name << "' is not present.");
    return *p;
}

const ParametricSmileConfiguration::Calibration& ParametricSmileConfiguration::calibration() const {
    return calibration_;
}

} // namespace data
} // namespace ore
