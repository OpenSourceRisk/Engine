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

/*! \file scenario/scenariodatautilities.hpp
    \brief Utility functions and structures useful for scenario data classes
    \ingroup scenario
*/

#pragma once

#include <orea/scenario/scenario.hpp>
#include <ored/utilities/xmlutils.hpp>
#include <map>
#include <set>
#include <string>

namespace ore {
namespace analytics {

// Linked curve is identified by a pair of strings, first is the curve type and second the curve key.
using LinkedCurveId = std::pair<std::string, std::string>;

bool isValidLinkedCurveType(const std::string& type);

// Utility used to populate linked curves.
void populateLinkedCurves(ore::data::XMLNode* node, const std::string& key, std::set<LinkedCurveId>& linkedCurves,
    std::map<LinkedCurveId, LinkedCurveId>& linkedCurveToParentCurve);

// Utility used to write linked curves to XML.
void linkedCurvesToXml(ore::data::XMLDocument& doc, ore::data::XMLNode* node,
    const std::set<LinkedCurveId>& linkedCurves);

// Simple structure to hold the shift details.
struct ShiftDetails {
    ShiftType type = ShiftType::Absolute;
    QuantLib::Real value = 0.0;
    bool valid = false;
};

} // namespace analytics
} // namespace ore
