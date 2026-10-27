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

#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <orea/scenario/stressscenariodata.hpp>

#include <ored/utilities/log.hpp>
#include <ored/utilities/to_string.hpp>
#include <ored/utilities/xmlutils.hpp>

#include <qle/termstructures/scenario.hpp>

using ore::data::parseListOfValues;
using ore::data::to_string;
using ore::data::XMLNode;
using QuantExt::parseShiftType;
using namespace QuantLib;
using namespace std;

namespace ore {
namespace analytics {

using RFKT = RiskFactorKey::KeyType;

namespace {

void curveShiftDataToXml(ore::data::XMLDocument& doc, XMLNode* node,
    const map<string, ext::shared_ptr<StressTestScenarioData::CurveShiftData>>& data, const string& identifier,
    const string& nodeName, const string& parentNodeName) {

    if (data.empty())
        return;

    auto parentNode = XMLUtils::addChild(doc, node, parentNodeName);
    for (const auto& [key, csd] : data) {

        auto childNode = XMLUtils::addChild(doc, parentNode, nodeName);
        XMLUtils::addAttribute(doc, childNode, identifier, key);

        if (csd->parData) {

            // Linked curves only applicable for par curves for now.
            linkedCurvesToXml(doc, childNode, csd->linkedCurves);

            const auto& pd = *csd->parData;
            auto psNode = XMLUtils::addChild(doc, childNode, "ParShift");
            XMLUtils::addChild(doc, psNode, "CurveId", pd.curveId);
            if (!pd.parCurveId.empty())
                XMLUtils::addChild(doc, psNode, "ParCurveId", pd.parCurveId);
            if (pd.shiftType)
                XMLUtils::addChild(doc, psNode, "ShiftType", ore::data::to_string(*pd.shiftType));

            auto shiftsNode = XMLUtils::addChild(doc, psNode, "Shifts");
            for (const auto& shift : pd.shifts) {
                auto shiftNode = XMLUtils::addChild(doc, shiftsNode, "Shift");
                if (shift.shiftType)
                    XMLUtils::addChild(doc, shiftNode, "ShiftType", ore::data::to_string(*shift.shiftType));
                if (!shift.quoteRegexStr.empty())
                    XMLUtils::addChild(doc, shiftNode, "QuoteRegex", shift.quoteRegexStr);
                if (!shift.quotes.empty()) {
                    XMLNode* quotesNode = XMLUtils::addChild(doc, shiftNode, "Quotes");
                    for (const string& quote : shift.quotes)
                        XMLUtils::addChild(doc, quotesNode, "Quote", quote);
                }
                XMLUtils::addChild(doc, shiftNode, "Shift", shift.shift);
            }

        } else {
            XMLUtils::addChild(doc, childNode, "ShiftType", ore::data::to_string(csd->shiftType));
            XMLUtils::addChild(doc, childNode, "ShiftingZeros", csd->shiftingZeros);
            XMLUtils::addGenericChildAsList(doc, childNode, "Shifts", csd->shifts);
            XMLUtils::addGenericChildAsList(doc, childNode, "ShiftTenors", csd->shiftTenors);
        }
    }
}

void volShiftDataToXml(ore::data::XMLDocument& doc, XMLNode* node,
    const std::map<std::string, ext::shared_ptr<StressTestScenarioData::VolShiftData>>& data,
    const std::string& identifier, const std::string& nodeName, const std::string& parentNodeName) {
    auto parentNode = XMLUtils::addChild(doc, node, parentNodeName);
    for (const auto& [key, data] : data) {
        auto childNode = XMLUtils::addChild(doc, parentNode, nodeName);
        XMLUtils::addAttribute(doc, childNode, identifier, key);
        XMLUtils::addChild(doc, childNode, "ShiftType", ore::data::to_string(data->shiftType));
        XMLUtils::addGenericChildAsList(doc, childNode, "Shifts", data->shifts);
        XMLUtils::addGenericChildAsList(doc, childNode, "ShiftExpiries", data->shiftExpiries);
    }
}

void commodityVolShiftDataToXml(
    ore::data::XMLDocument& doc, XMLNode* node,
    const std::map<std::string, ext::shared_ptr<StressTestScenarioData::CommodityVolShiftData>>& data,
    const std::string& identifier, const std::string& nodeName, const std::string& parentNodeName) {
    auto parentNode = XMLUtils::addChild(doc, node, parentNodeName);
    for (const auto& [key, data] : data) {
        auto childNode = XMLUtils::addChild(doc, parentNode, nodeName);
        XMLUtils::addAttribute(doc, childNode, identifier, key);
        XMLUtils::addChild(doc, childNode, "ShiftType", ore::data::to_string(data->shiftType));
        XMLUtils::addGenericChildAsList(doc, childNode, "Shifts", data->shifts);
        XMLUtils::addGenericChildAsList(doc, childNode, "ShiftExpiries", data->shiftExpiries);
        XMLUtils::addGenericChildAsList(doc, childNode, "ShiftMoneyness", data->shiftMoneyness);
    }
}

void intradayPowerShiftDataToXml(
    ore::data::XMLDocument& doc, XMLNode* node,
    const std::map<std::string, ext::shared_ptr<StressTestScenarioData::IntradayPowerShiftData>>& data,
    const std::string& identifier, const std::string& nodeName, const std::string& parentNodeName) {
    auto parentNode = XMLUtils::addChild(doc, node, parentNodeName);
    for (const auto& [key, data] : data) {
        auto childNode = XMLUtils::addChild(doc, parentNode, nodeName);
        XMLUtils::addAttribute(doc, childNode, identifier, key);
        XMLUtils::addChild(doc, childNode, "ShiftType", ore::data::to_string(data->shiftType));
        XMLUtils::addGenericChildAsList(doc, childNode, "Shifts", data->shifts);
        XMLUtils::addGenericChildAsList(doc, childNode, "ShiftTenors", data->shiftTenors);
    }
}

void fxVolDataToXml(ore::data::XMLDocument& doc, XMLNode* node,
    const std::map<std::string, ext::shared_ptr<StressTestScenarioData::FXVolShiftData>>& shiftdata,
    const std::string& identifier, const std::string& nodeName, const std::string& parentNodeName) {
    auto parentNode = XMLUtils::addChild(doc, node, parentNodeName);
    for (const auto& [key, data] : shiftdata) {
        if (data->mode == StressTestScenarioData::FXVolShiftData::AtmShiftMode::Explicit) {
            auto childNode = XMLUtils::addChild(doc, parentNode, nodeName);
            XMLUtils::addAttribute(doc, childNode, identifier, key);
            XMLUtils::addChild(doc, childNode, "ShiftType", ore::data::to_string(data->shiftType));
            XMLUtils::addGenericChildAsList(doc, childNode, "Shifts", data->shifts);
            XMLUtils::addGenericChildAsList(doc, childNode, "ShiftExpiries", data->shiftExpiries);
        }
        else if (data->mode == StressTestScenarioData::FXVolShiftData::AtmShiftMode::Unadjusted) {
            auto childNode = XMLUtils::addChild(doc, parentNode, nodeName);
            XMLUtils::addAttribute(doc, childNode, identifier, key);
            auto weightedShiftsNode = XMLUtils::addChild(doc, childNode, "WeightedShifts");
            XMLUtils::addChild(doc, weightedShiftsNode, "WeightingSchema", "Unadjusted");
            XMLUtils::addChild(doc, weightedShiftsNode, "Shift", data->shifts.front());
            XMLUtils::addChild(doc, weightedShiftsNode, "Tenor", data->shiftExpiries.front());
        }
        else if (data->mode == StressTestScenarioData::FXVolShiftData::AtmShiftMode::Weighted) {
            QL_REQUIRE(data->shifts.size() == 1, "Internal Error: WeightedShift should have only one shift, please "
                "check construction of FxVolShiftData");
            QL_REQUIRE(data->shiftExpiries.size() == 1, "Internal Error: WeightedShift should have only one shift, "
                "please check construction of FxVolShiftData");
            auto childNode = XMLUtils::addChild(doc, parentNode, nodeName);
            XMLUtils::addAttribute(doc, childNode, identifier, key);
            auto weightedShiftsNode = XMLUtils::addChild(doc, childNode, "WeightedShifts");
            XMLUtils::addChild(doc, weightedShiftsNode, "WeightingSchema", "Weighted");
            XMLUtils::addChild(doc, weightedShiftsNode, "Shift", data->shifts.front());
            XMLUtils::addChild(doc, weightedShiftsNode, "Tenor", data->shiftExpiries.front());
            XMLUtils::addGenericChildAsList(doc, weightedShiftsNode, "ShiftWeights", data->weights);
            XMLUtils::addGenericChildAsList(doc, weightedShiftsNode, "WeightTenors", data->weightTenors);
        }
        else {
            QL_FAIL("internal error: unexpected FxVolShiftData, expected Explicit Shifts, Unadjusted or weighted "
                "shifts, contact dev");
        }
    }
}

void spotShiftDataToXml(ore::data::XMLDocument& doc, XMLNode* node,
    const std::map<std::string, ext::shared_ptr<StressTestScenarioData::SpotShiftData>>& data,
    const std::string& identifier, const std::string& nodeName) {
    auto parentNode = XMLUtils::addChild(doc, node, nodeName + "s");
    for (const auto& [key, data] : data) {
        auto childNode = XMLUtils::addChild(doc, parentNode, nodeName);
        XMLUtils::addAttribute(doc, childNode, identifier, key);
        XMLUtils::addChild(doc, childNode, "ShiftType", ore::data::to_string(data->shiftType));
        XMLUtils::addChild(doc, childNode, "ShiftSize", data->shiftSize);
    }
}

} // namespace

StressTestScenarioData::ParShift::ParShift(string quoteRegexStr, Real shift, ext::optional<ShiftType> shiftType)
    : quoteRegexStr(std::move(quoteRegexStr)), shift(shift), shiftType(std::move(shiftType)) {

    try {
        quoteRegex.emplace(this->quoteRegexStr);
    } catch (const std::regex_error& e) {
        QL_FAIL("ParShift: invalid quote regex '" << this->quoteRegexStr << "' (" << e.what() << "). "
            "Please correct the configuration.");
    }
}

bool StressTestScenarioData::ParShift::appliesToQuote(const std::string& quoteName) const {
    if (quoteRegex)
        return std::regex_match(quoteName, *quoteRegex);
    else if (!quotes.empty())
        return quotes.contains(quoteName);
    else
        return true;
}

ShiftDetails StressTestScenarioData::CurveShiftParData::getShift(const string& quoteName) const {

    // If quoteName is matched by a ParShift that has neither a quoteRegexStr nor quotes, store it here.
    ext::optional<ShiftDetails> resultDefault;
    // If quoteName is matched by a quote in ParShift quotes, store it here.
    ext::optional<ShiftDetails> resultQuotes;
    // If quoteName is matched by a ParShift regex, store it here.
    ext::optional<ShiftDetails> resultRegex;

    // Store an already matched regex for better error messages in case of multiple matches.
    string matchedRegex;

    // Small helper to resolve the shift type for a given ParShift.
    auto resolveShiftType = [&](const ParShift& parShift) -> ext::optional<ShiftType> {
        return parShift.shiftType ? parShift.shiftType : shiftType;
    };

    for (const auto& parShift : shifts) {

        if (!parShift.appliesToQuote(quoteName))
            continue;

        auto resolvedShiftType = resolveShiftType(parShift);

        if (!parShift.quoteRegexStr.empty()) {
            QL_REQUIRE(!resultRegex, "getShift: quote '" << quoteName << "' matched by multiple regexes. "
                "Current: " << parShift.quoteRegexStr << ", previous: " << matchedRegex << ".");

            if (!resolvedShiftType) {
                WLOG("getShift: quote '" << quoteName << "' is matched by regex " << parShift.quoteRegexStr
                    << " but there is no shift type and no default is provided. Need to skip this match.");
                continue;
            }

            resultRegex = ShiftDetails{ *resolvedShiftType, parShift.shift, true};
            matchedRegex = parShift.quoteRegexStr;

        } else if (!parShift.quotes.empty()) {
            QL_REQUIRE(!resultQuotes, "getShift: quote '" << quoteName << "' appears in multiple sets of quotes.");

            if (!resolvedShiftType) {
                WLOG("getShift: quote '" << quoteName << "' appears in a set of quotes"
                    " but there is no shift type and no default is provided. Need to skip this match.");
                continue;
            }

            resultQuotes = ShiftDetails{ *resolvedShiftType, parShift.shift, true};

        } else {
            QL_REQUIRE(!resultDefault, "getShift: quote '" << quoteName << "' already matched by a default shift.");

            if (!resolvedShiftType) {
                WLOG("getShift: quote '" << quoteName << "' is matched by a default shift but it has"
                    " no shift type and no default is provided. Need to skip this match.");
                continue;
            }

            resultDefault = ShiftDetails{ *resolvedShiftType, parShift.shift, true };
        }
    }

    // Exact quote beats a regex match which in turn beats a default match. This is the order of precedence.
    if (resultQuotes)
        return *resultQuotes;
    else if (resultRegex)
        return *resultRegex;
    else if (resultDefault)
        return *resultDefault;
    else
        // Users can legitimately ignore quotes in a stress test configuration so just use a 0 shift in this case.
        return ShiftDetails{ShiftType::Absolute, 0.0, true};
}

bool StressTestScenarioData::containsParCurves() const {
    return !parShiftCurves_.empty();
}

void StressTestScenarioData::fromXML(XMLNode* root) {

    data_.clear();
    parShiftCurves_.clear();
    nonParShiftCurves_.clear();

    XMLNode* node = XMLUtils::locateNode(root, "StressTesting");
    XMLUtils::checkNode(node, "StressTesting");

    useSpreadedTermStructures_ =
        ore::data::parseBool(XMLUtils::getChildValue(node, "UseSpreadedTermStructures", false, "false"));

    for (XMLNode* testCase : XMLUtils::children(node, "StressTest")) {

        StressTestData test;
        test.label = XMLUtils::getAttribute(testCase, "id");
        DLOG("Load stress test label " << test.label);

        DLOG("Get date / date shift");
        auto date = XMLUtils::getChildValue(testCase, "Date", false);
        if (!date.empty()) {
            auto parsed = data::parseDateOrPeriod(date);
            std::visit([&test](const auto& value) { test.date = value; }, parsed);
        }

        DLOG("Get par shift parameters");
        XMLNode* parShiftsNode = XMLUtils::getChildNode(testCase, "ParShifts");
        if (parShiftsNode) {
            test.irCurveParShifts = XMLUtils::getChildValueAsBool(parShiftsNode, "IRCurves", false, false);
            test.irCapFloorParShifts =
                XMLUtils::getChildValueAsBool(parShiftsNode, "CapFloorVolatilities", false, false);
            test.creditCurveParShifts =
                XMLUtils::getChildValueAsBool(parShiftsNode, "SurvivalProbability", false, false);
        }

        DLOG("Get recovery rate shift parameters");
        test.recoveryRateShifts.clear();
        XMLNode* recoveryRates = XMLUtils::getChildNode(testCase, "RecoveryRates");
        if (recoveryRates) {
            for (XMLNode* child = XMLUtils::getChildNode(recoveryRates, "RecoveryRate"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string isin = XMLUtils::getAttribute(child, "id");
                DLOG("Loading stress parameters for recovery rate for " << isin);
                SpotShiftData data;
                data.shiftSize = XMLUtils::getChildValueAsDouble(child, "ShiftSize", true);
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType", true));
                test.recoveryRateShifts[isin] = ext::make_shared<SpotShiftData>(data);
            }
        }

        DLOG("Get survival probability shift parameters");
        test.survivalProbabilityShifts.clear();
        XMLNode* survivalProbability = XMLUtils::getChildNode(testCase, "SurvivalProbabilities");
        if (survivalProbability) {
            for (XMLNode* child = XMLUtils::getChildNode(survivalProbability, "SurvivalProbability"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string name = XMLUtils::getAttribute(child, "name");
                DLOG("Loading stress parameters for survival probability for " << name);
                CurveShiftData data;
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType", true));
                data.shiftingZeros = XMLUtils::getChildValueAsBool(
                    child, "ShiftingZeros", data.shiftType == ShiftType::EqualTo ? true : false, true);
                data.shifts = XMLUtils::getChildrenValuesAsDoublesCompact(child, "Shifts", true);
                data.shiftTenors = ore::data::parseListOfValues<ScenarioCurvePillar>(
                    XMLUtils::getChildValue(child, "ShiftTenors", true), &parseScenarioCurvePillar);
                QL_REQUIRE(data.shifts.size() == data.shiftTenors.size(),
                           "number of tenors and shifts does not match in survival probability stress data");
                QL_REQUIRE(data.shifts.size() > 0, "no shifts provided in survival probability stress data");
                test.survivalProbabilityShifts[name] = ext::make_shared<CurveShiftData>(data);
            }
        }

        yieldCurveShiftDataFromXML(testCase, "DiscountCurves", "DiscountCurve", "ccy", test.discountCurveShifts);
        yieldCurveShiftDataFromXML(testCase, "IndexCurves", "IndexCurve", "index", test.indexCurveShifts);
        yieldCurveShiftDataFromXML(testCase, "YieldCurves", "YieldCurve", "name", test.yieldCurveShifts);

        DLOG("Get FX spot stress parameters");
        test.fxShifts.clear();
        XMLNode* fxSpots = XMLUtils::getChildNode(testCase, "FxSpots");
        if (fxSpots) {
            for (XMLNode* child = XMLUtils::getChildNode(fxSpots, "FxSpot"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string ccypair = XMLUtils::getAttribute(child, "ccypair");
                DLOG("Loading stress parameters for FX " << ccypair);
                SpotShiftData data;
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType", true));
                data.shiftSize = XMLUtils::getChildValueAsDouble(child, "ShiftSize", true);
                test.fxShifts[ccypair] = ext::make_shared<SpotShiftData>(data);
            }
        }

        DLOG("Get fx vol stress parameters");
        test.fxVolShifts.clear();
        XMLNode* fxVols = XMLUtils::getChildNode(testCase, "FxVolatilities");
        if (fxVols) {
            for (XMLNode* child = XMLUtils::getChildNode(fxVols, "FxVolatility"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string ccypair = XMLUtils::getAttribute(child, "ccypair");
                DLOG("Loading stress parameters for FX vols " << ccypair);
                auto shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType"));
                XMLNode* shiftsNode = XMLUtils::getChildNode(child, "Shifts");
                XMLNode* shiftExpiriesNode = XMLUtils::getChildNode(child, "ShiftExpiries");
                XMLNode* weightedShiftsNode = XMLUtils::getChildNode(child, "WeightedShifts");
                if ((shiftsNode != nullptr) && (shiftExpiriesNode != nullptr)) {
                    FXVolShiftData data;
                    data.mode = FXVolShiftData::AtmShiftMode::Explicit;
                    data.shiftType = shiftType;
                    data.shifts = XMLUtils::getNodeValueAsDoublesCompact(shiftsNode);
                    data.shiftExpiries = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftExpiries", true);
                    QL_REQUIRE(data.shifts.size() == data.shiftExpiries.size(),
                               "Length of shifts " << data.shifts.size() << " does not match length of shiftExpiries "
                                                   << data.shiftExpiries.size()
                                                   << ". Please check stresstest config for FxVol " << ccypair);
                    test.fxVolShifts[ccypair] = ext::make_shared<FXVolShiftData>(data);
                } else if (weightedShiftsNode != nullptr) {
                    std::string weightingSchema = XMLUtils::getChildValue(weightedShiftsNode, "WeightingSchema", true);
                    boost::to_lower(weightingSchema);
                    FXVolShiftData data;
                    data.shiftType = shiftType;
                    if (weightingSchema == "unadjusted") {
                        data.mode = FXVolShiftData::AtmShiftMode::Unadjusted;
                        data.shifts =
                            std::vector<Real>(1, XMLUtils::getChildValueAsDouble(weightedShiftsNode, "Shift", true));
                        data.shiftExpiries =
                            std::vector<Period>(1, XMLUtils::getChildValueAsPeriod(weightedShiftsNode, "Tenor", true));
                    } else if (weightingSchema == "weighted") {
                        data.mode = FXVolShiftData::AtmShiftMode::Weighted;
                        data.shifts =
                            std::vector<Real>(1, XMLUtils::getChildValueAsDouble(weightedShiftsNode, "Shift", true));
                        data.shiftExpiries =
                            std::vector<Period>(1, XMLUtils::getChildValueAsPeriod(weightedShiftsNode, "Tenor", true));
                        data.weights =
                            XMLUtils::getChildrenValuesAsDoublesCompact(weightedShiftsNode, "ShiftWeights", true);
                        data.weightTenors =
                            XMLUtils::getChildrenValuesAsPeriods(weightedShiftsNode, "WeightTenors", true);
                        QL_REQUIRE(data.weights.size() == data.weightTenors.size(),
                                   "Length of weights "
                                       << data.weights.size() << " does not match length of weightTenors "
                                       << data.weightTenors.size() << ". Please check stresstest config for FxVol "
                                       << ccypair);

                    } else {
                        QL_FAIL("FxVolStressTestData: unexpected weighting scheme, got "
                                << weightingSchema << " expected 'unadjusted' or 'weighted', please check config for "
                                << ccypair);
                    }
                    test.fxVolShifts[ccypair] = ext::make_shared<FXVolShiftData>(data);
                } else {
                    QL_FAIL(
                        "Expect either Shifts and Shiftsexpiries nodes or a WeightedShifts node, please check config "
                        "for FxVolStressScenario "
                        << ccypair);
                }
            }
        }

        DLOG("Get Equity spot stress parameters");
        test.equityShifts.clear();
        XMLNode* equitySpots = XMLUtils::getChildNode(testCase, "EquitySpots");
        if (equitySpots) {
            for (XMLNode* child = XMLUtils::getChildNode(equitySpots, "EquitySpot"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string equity = XMLUtils::getAttribute(child, "equity");
                DLOG("Loading stress parameters for Equity " << equity);
                SpotShiftData data;
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType", true));
                data.shiftSize = XMLUtils::getChildValueAsDouble(child, "ShiftSize", true);
                test.equityShifts[equity] = ext::make_shared<SpotShiftData>(data);
            }
        }

        DLOG("Get equity vol stress parameters");
        test.equityVolShifts.clear();
        XMLNode* equityVols = XMLUtils::getChildNode(testCase, "EquityVolatilities");
        if (equityVols) {
            for (XMLNode* child = XMLUtils::getChildNode(equityVols, "EquityVolatility"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string equity = XMLUtils::getAttribute(child, "equity");
                DLOG("Loading stress parameters for Equity vols " << equity);
                VolShiftData data;
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType"));
                data.shifts = XMLUtils::getChildrenValuesAsDoublesCompact(child, "Shifts", true);
                data.shiftExpiries = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftExpiries", true);
                test.equityVolShifts[equity] = ext::make_shared<VolShiftData>(data);
            }
        }

        DLOG("Get commodity curve shift parameters");
        test.commodityCurveShifts.clear();
        XMLNode* commodityCurves = XMLUtils::getChildNode(testCase, "CommodityCurves");
        if (commodityCurves) {
            for (XMLNode* child = XMLUtils::getChildNode(commodityCurves, "CommodityCurve"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string commodity = XMLUtils::getAttribute(child, "commodity");
                DLOG("Loading stress parameters for commodity curve " << commodity);
                CurveShiftData data;
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType", true));
                data.shifts = XMLUtils::getChildrenValuesAsDoublesCompact(child, "Shifts", true);
                data.shiftTenors = ore::data::parseListOfValues<ScenarioCurvePillar>(
                    XMLUtils::getChildValue(child, "ShiftTenors", true), &parseScenarioCurvePillar);
                QL_REQUIRE(data.shifts.size() == data.shiftTenors.size(),
                           "number of tenors ("
                               << data.shiftTenors.size() << ") and shifts (" << data.shifts.size()
                               << ") does not match in commodity curve stress data for commodity = " << commodity);
                QL_REQUIRE(data.shifts.size() > 0,
                           "no shifts provided in commodity curve stress data for commodity = " << commodity);
                test.commodityCurveShifts[commodity] = ext::make_shared<CurveShiftData>(data);
            }
        }

        DLOG("Get intraday power curve shift parameters");
        test.intradayPowerCurveShifts.clear();
        XMLNode* intradayPowerCurves = XMLUtils::getChildNode(testCase, "IntradayPowerCurves");
        if (intradayPowerCurves) {
            for (XMLNode* child = XMLUtils::getChildNode(intradayPowerCurves, "IntradayPowerCurve"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string name = XMLUtils::getAttribute(child, "name");
                DLOG("Loading stress parameters for intraday power curve " << name);
                IntradayPowerShiftData data;
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType", true));
                data.shifts = XMLUtils::getChildrenValuesAsDoublesCompact(child, "Shifts", true);
                data.shiftTenors = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftTenors", true);
                QL_REQUIRE(data.shifts.size() == data.shiftTenors.size(),
                           "number of tenors ("
                               << data.shiftTenors.size() << ") and shifts (" << data.shifts.size()
                               << ") does not match in intraday power curve stress data for curve = " << name);
                QL_REQUIRE(data.shifts.size() > 0,
                           "no shifts provided in intraday power curve stress data for curve = " << name);
                test.intradayPowerCurveShifts[name] = ext::make_shared<IntradayPowerShiftData>(data);
            }
        }

        DLOG("Get commodity vol stress parameters");
        test.commodityVolShifts.clear();
        XMLNode* commodityVols = XMLUtils::getChildNode(testCase, "CommodityVolatilities");
        if (commodityVols) {
            for (XMLNode* child = XMLUtils::getChildNode(commodityVols, "CommodityVolatility"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string commodity = XMLUtils::getAttribute(child, "commodity");
                DLOG("Loading stress parameters for Commodity vols " << commodity);
                CommodityVolShiftData data;
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType"));
                data.shifts = XMLUtils::getChildrenValuesAsDoublesCompact(child, "Shifts", true);
                data.shiftExpiries = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftExpiries", true);
                data.shiftMoneyness = XMLUtils::getChildrenValuesAsDoublesCompact(child, "ShiftMoneyness", true);
                test.commodityVolShifts[commodity] = ext::make_shared<CommodityVolShiftData>(data);
            }
        }

        DLOG("Get swaption vol stress parameters");
        test.swaptionVolShifts.clear();
        XMLNode* swaptionVols = XMLUtils::getChildNode(testCase, "SwaptionVolatilities");
        if (swaptionVols) {
            for (XMLNode* child = XMLUtils::getChildNode(swaptionVols, "SwaptionVolatility"); child;
                 child = XMLUtils::getNextSibling(child)) {

                string key = XMLUtils::getAttribute(child, "key");
                if (key.empty()) {
                    string ccyAttr = XMLUtils::getAttribute(child, "ccy");
                    if (!ccyAttr.empty()) {
                        key = ccyAttr;
                        WLOG("StressScenarioData: attribute 'ccy' for SwaptionVolatilities is deprecated, use 'key' "
                             "instead.");
                    }
                }
                DLOG("Loading stress parameters for swaption vols " << key);
                SwaptionVolShiftData data;
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType", true));
                data.shiftTerms = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftTerms", true);
                data.shiftExpiries = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftExpiries", true);
                XMLNode* shiftSizes = XMLUtils::getChildNode(child, "Shifts");
                data.parallelShiftSize = 0.0;
                for (XMLNode* child2 = XMLUtils::getChildNode(shiftSizes, "Shift"); child2;
                     child2 = XMLUtils::getNextSibling(child2)) {
                    string expiry = XMLUtils::getAttribute(child2, "expiry");
                    string term = XMLUtils::getAttribute(child2, "term");
                    if (expiry == "" && term == "")
                        data.parallelShiftSize = ore::data::parseReal(XMLUtils::getNodeValue(child2));
                    else {
                        QL_REQUIRE(expiry != "" && term != "",
                                   "expiry and term attributes required on shift size nodes");
                        Period e = ore::data::parsePeriod(expiry);
                        Period t = ore::data::parsePeriod(term);
                        Real value = ore::data::parseReal(XMLUtils::getNodeValue(child2));
                        pair<Period, Period> shiftKey(e, t);
                        data.shifts[shiftKey] = value;
                    }
                }
                test.swaptionVolShifts[key] = ext::make_shared<SwaptionVolShiftData>(data);
            }
        }

        DLOG("Get cap/floor vol stress parameters");
        test.capVolShifts.clear();
        XMLNode* capVols = XMLUtils::getChildNode(testCase, "CapFloorVolatilities");
        if (capVols) {
            for (XMLNode* child = XMLUtils::getChildNode(capVols, "CapFloorVolatility"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string key = XMLUtils::getAttribute(child, "key");
                if (key.empty()) {
                    string ccyAttr = XMLUtils::getAttribute(child, "ccy");
                    if (!ccyAttr.empty()) {
                        key = ccyAttr;
                        WLOG("StressScenarioData: 'ccy' is deprecated as an attribute for CapFloorVolatilities, use "
                             "'key' "
                             "instead.");
                    }
                }
                CapFloorVolShiftData data;
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType", true));
                data.shiftExpiries = XMLUtils::getChildrenValuesAsPeriods(child, "ShiftExpiries", true);
                data.shiftStrikes = XMLUtils::getChildrenValuesAsDoublesCompact(child, "ShiftStrikes", false);
                XMLNode* shiftSizesNode = XMLUtils::getChildNode(child, "Shifts");
                for (XMLNode* shiftNode = XMLUtils::getChildNode(shiftSizesNode, "Shift"); shiftNode;
                     shiftNode = XMLUtils::getNextSibling(shiftNode)) {
                    Period tenor = ore::data::parsePeriod(XMLUtils::getAttribute(shiftNode, "tenor"));
                    data.shifts[tenor] = XMLUtils::getNodeValueAsDoublesCompact(shiftNode);
                    QL_REQUIRE((data.shiftStrikes.empty() && data.shifts[tenor].size() == 1) ||
                                   (data.shifts[tenor].size() == data.shiftStrikes.size()),
                               "StressScenarioData: CapFloor " << key << ": Mismatch between size of strikes ("
                                                               << data.shiftStrikes.size() << ") and shifts ("
                                                               << data.shifts[tenor].size() << ") for tenor "
                                                               << ore::data::to_string(tenor));
                }
                QL_REQUIRE(data.shifts.size() == data.shiftExpiries.size(),
                           "StressScenarioData: CapFloor " << key << ": Mismatch between size of expiries ("
                                                           << data.shiftExpiries.size() << ") and shifts("
                                                           << data.shifts.size() << ")");
                test.capVolShifts[key] = ext::make_shared<CapFloorVolShiftData>(data);
            }
        }

        DLOG("Get Security spread stress parameters");
        test.securitySpreadShifts.clear();
        XMLNode* securitySpreads = XMLUtils::getChildNode(testCase, "SecuritySpreads");
        if (securitySpreads) {
            for (XMLNode* child = XMLUtils::getChildNode(securitySpreads, "SecuritySpread"); child;
                 child = XMLUtils::getNextSibling(child)) {
                string bond = XMLUtils::getAttribute(child, "security");
                DLOG("Loading stress parameters for Security spreads " << bond);
                SpotShiftData data;
                data.shiftType = QuantExt::parseShiftType(XMLUtils::getChildValue(child, "ShiftType", true));
                data.shiftSize = XMLUtils::getChildValueAsDouble(child, "ShiftSize", true);
                test.securitySpreadShifts[bond] = ext::make_shared<SpotShiftData>(data);
            }
        }

        data_.push_back(test);
        DLOG("Loading stress test label " << test.label << " done");
    }

    validate(data_);

    DLOG("Loading stress tests done");
}

XMLNode* StressTestScenarioData::toXML(ore::data::XMLDocument& doc) const {
    XMLNode* node = doc.allocNode("StressTesting");

    XMLUtils::addChild(doc, node, "UseSpreadedTermStructures", ore::data::to_string(useSpreadedTermStructures_));
    for (const auto& test : data_) {
        // Add test node
        auto testNode = XMLUtils::addChild(doc, node, "StressTest");
        XMLUtils::addAttribute(doc, testNode, "id", test.label);
        // Add Par Shifts node
        auto parShiftsNode = XMLUtils::addChild(doc, testNode, "ParShifts");
        XMLUtils::addChild(doc, parShiftsNode, "IRCurves", test.irCurveParShifts);
        XMLUtils::addChild(doc, parShiftsNode, "CapFloorVolatilities", test.irCapFloorParShifts);
        XMLUtils::addChild(doc, parShiftsNode, "SurvivalProbability", test.creditCurveParShifts);

        // IR
        if (!test.discountCurveShifts.empty())
            curveShiftDataToXml(doc, testNode, test.discountCurveShifts, "ccy", "DiscountCurve", "DiscountCurves");
        if (!test.indexCurveShifts.empty())
            curveShiftDataToXml(doc, testNode, test.indexCurveShifts, "index", "IndexCurve", "IndexCurves");
        if (!test.yieldCurveShifts.empty())
            curveShiftDataToXml(doc, testNode, test.yieldCurveShifts, "name", "YieldCurve", "YieldCurves");

        if (!test.capVolShifts.empty()) {
            DLOG("Write capFloor vol stress parameters");
            XMLNode* capFloorVolsNode = XMLUtils::addChild(doc, testNode, "CapFloorVolatilities");
            for (const auto& [key, data] : test.capVolShifts) {
                XMLNode* capFloorVolNode = XMLUtils::addChild(doc, capFloorVolsNode, "CapFloorVolatility");
                XMLUtils::addAttribute(doc, capFloorVolNode, "key", key);
                XMLUtils::addChild(doc, capFloorVolNode, "ShiftType", ore::data::to_string(data->shiftType));
                XMLNode* shiftSizesNode = XMLUtils::addChild(doc, capFloorVolNode, "Shifts");
                for (const auto& [tenor, shifts] : data->shifts) {
                    XMLUtils::addGenericChildAsList(doc, shiftSizesNode, "Shift", shifts, "tenor",
                                                    ore::data::to_string(tenor));
                }
                XMLUtils::addGenericChildAsList(doc, capFloorVolNode, "ShiftExpiries", data->shiftExpiries);
                XMLUtils::addGenericChildAsList(doc, capFloorVolNode, "ShiftStrikes", data->shiftStrikes);
            }
        }

        if (!test.swaptionVolShifts.empty()) {
            // SwaptionVolData
            // TODO: SwaptionVolData Missing
            DLOG("Write swaption vol stress parameters");
            XMLNode* swaptionVolsNode = XMLUtils::addChild(doc, testNode, "SwaptionVolatilities");
            const std::vector<std::string> swaptionAttributeNames = {"expiry", "term"};
            for (const auto& [key, data] : test.swaptionVolShifts) {
                XMLNode* swaptionVolNode = XMLUtils::addChild(doc, swaptionVolsNode, "SwaptionVolatility");
                XMLUtils::addAttribute(doc, swaptionVolNode, "key", key);
                XMLUtils::addChild(doc, swaptionVolNode, "ShiftType", ore::data::to_string(data->shiftType));

                XMLNode* shiftSizesNode = XMLUtils::addChild(doc, swaptionVolNode, "Shifts");

                if (data->shifts.empty()) {
                    XMLUtils::addChild(doc, shiftSizesNode, "Shift", ore::data::to_string(data->parallelShiftSize),
                                       swaptionAttributeNames, {"", ""});
                } else {
                    for (const auto& [key, shift] : data->shifts) {
                        const auto& [expiry, term] = key;
                        std::vector<std::string> attributeValues = {ore::data::to_string(expiry),
                                                                    ore::data::to_string(term)};
                        XMLUtils::addChild(doc, shiftSizesNode, "Shift", ore::data::to_string(shift),
                                           swaptionAttributeNames, attributeValues);
                    }
                }
                XMLUtils::addGenericChildAsList(doc, swaptionVolNode, "ShiftExpiries", data->shiftExpiries);
                XMLUtils::addGenericChildAsList(doc, swaptionVolNode, "ShiftTerms", data->shiftTerms);
            }
        }

        // Credit
        if (!test.survivalProbabilityShifts.empty())
            curveShiftDataToXml(doc, testNode, test.survivalProbabilityShifts, "name", "SurvivalProbability",
                                "SurvivalProbabilities");
        if (!test.recoveryRateShifts.empty())
            spotShiftDataToXml(doc, testNode, test.recoveryRateShifts, "id", "RecoveryRate");
        if (!test.securitySpreadShifts.empty())
            spotShiftDataToXml(doc, testNode, test.securitySpreadShifts, "security", "SecuritySpread");

        // Equity
        if (!test.equityShifts.empty())
            spotShiftDataToXml(doc, testNode, test.equityShifts, "equity", "EquitySpot");
        if (!test.equityVolShifts.empty())
            volShiftDataToXml(doc, testNode, test.equityVolShifts, "equity", "EquityVolatility", "EquityVolatilities");

        // Commodity
        if (!test.commodityCurveShifts.empty())
            curveShiftDataToXml(doc, testNode, test.commodityCurveShifts, "commodity", "CommodityCurve",
                                "CommodityCurves");
        if (!test.intradayPowerCurveShifts.empty())
            intradayPowerShiftDataToXml(doc, testNode, test.intradayPowerCurveShifts, "name", "IntradayPowerCurve",
                                        "IntradayPowerCurves");
        if (!test.commodityVolShifts.empty())
            commodityVolShiftDataToXml(doc, testNode, test.commodityVolShifts, "commodity", "CommodityVolatility",
                                       "CommodityVolatilities");

        // FX
        if (!test.fxShifts.empty())
            spotShiftDataToXml(doc, testNode, test.fxShifts, "ccypair", "FxSpot");
        if (!test.fxVolShifts.empty())
            fxVolDataToXml(doc, testNode, test.fxVolShifts, "ccypair", "FxVolatility", "FxVolatilities");
    }
    return node;
}

void StressTestScenarioData::setData(const vector<StressTestData>& data) {
    parShiftCurves_.clear();
    nonParShiftCurves_.clear();
    data_ = data;
    populateLinkedCurves(data_);
    validate(data_);
}

void StressTestScenarioData::setData(const StressTestData& data) {
    populateLinkedCurves(data);
    validate(data);
    data_.push_back(data);
}

void StressTestScenarioData::yieldCurveShiftDataFromXML(XMLNode* testCaseNode, const string& containerName,
    const string& childName, const string& keyAttr, map<string, ext::shared_ptr<CurveShiftData>>& shiftDataMap) {

    DLOG("Get " << childName << " shift parameters.");

    shiftDataMap.clear();

    // `containerName` is DiscountCurves, IndexCurves or YieldCurves.
    XMLNode* curvesNode = XMLUtils::getChildNode(testCaseNode, containerName);
    if (!curvesNode)
        return;

    // Each DiscountCurve under DiscountCurves, IndexCurve under IndexCurves or YieldCurve under YieldCurves.
    for (XMLNode* curveNode : XMLUtils::children(curvesNode, childName)) {

        string key = XMLUtils::getAttribute(curveNode, keyAttr);
        DLOG("Loading stress parameters for " << childName << " " << key);

        ext::shared_ptr<CurveShiftData> data;
        if (XMLNode* psNode = XMLUtils::getChildNode(curveNode, "ParShift"); psNode) {
            shiftDataMap[key] = yieldCurveParShiftDataFromXML(curveNode, psNode, childName, key);
        } else {
            shiftDataMap[key] = yieldCurveZeroShiftDataFromXML(curveNode, childName, key);
        }
    }
}

ext::shared_ptr<StressTestScenarioData::CurveShiftData> StressTestScenarioData::yieldCurveZeroShiftDataFromXML(
    XMLNode* curveNode, const string& curveType, const string& curveName) {

    auto data = ext::make_shared<CurveShiftData>();
    data->shiftType = parseShiftType(XMLUtils::getChildValue(curveNode, "ShiftType", true));
    bool shiftingZerosMandatory = data->shiftType == ShiftType::EqualTo ? true : false;
    data->shiftingZeros = XMLUtils::getChildValueAsBool(curveNode, "ShiftingZeros", shiftingZerosMandatory, true);
    data->shifts = XMLUtils::getChildrenValuesAsDoublesCompact(curveNode, "Shifts", true);
    string shiftTenorsStr = XMLUtils::getChildValue(curveNode, "ShiftTenors", true);
    data->shiftTenors = parseListOfValues<ScenarioCurvePillar>(shiftTenorsStr, &parseScenarioCurvePillar);
    QL_REQUIRE(data->shifts.size() == data->shiftTenors.size(), "number of tenors (" << data->shiftTenors.size()
        << ") and shifts (" << data->shifts.size() << ") does not match in stress data for "
        << curveType << " " << curveName);
    QL_REQUIRE(!data->shifts.empty(), "no shifts provided in stress data for " << curveType << " " << curveName);

    return data;
}

ext::shared_ptr<StressTestScenarioData::CurveShiftData> StressTestScenarioData::yieldCurveParShiftDataFromXML(
    XMLNode* curveNode, XMLNode* parShiftNode, const string& curveType, const string& curveName) {

    // Create and populate the CurveShiftParData.
    auto cspd = ext::make_shared<CurveShiftParData>();

    // Must supply a curve ID. This is the curve ID that is used to look up the curve defn. in curve configurations.
    cspd->curveId = XMLUtils::getChildValue(parShiftNode, "CurveId");
    QL_REQUIRE(!cspd->curveId.empty(), "ParShift node for " << curveType << " " << curveName
        << " does not provide a non-empty 'CurveId' value.");

    cspd->parCurveId = XMLUtils::getChildValue(parShiftNode, "ParCurveId");

    if (XMLNode* shiftTypeNode = XMLUtils::getChildNode(parShiftNode, "ShiftType"); shiftTypeNode)
        cspd->shiftType = parseShiftType(XMLUtils::getNodeValue(shiftTypeNode));

    XMLNode* shiftsNode = XMLUtils::getChildNode(parShiftNode, "Shifts");
    QL_REQUIRE(shiftsNode, "StressTestScenarioData: 'Shifts' node not found in 'ParShift' for "
        << curveType << " " << curveName);

    for (XMLNode* shiftNode : XMLUtils::children(shiftsNode, "Shift")) {

        auto quotes = XMLUtils::getChildrenValues(shiftNode, "Quotes", "Quote");
        string quoteRegexStr = XMLUtils::getChildValue(shiftNode, "QuoteRegex");
        QL_REQUIRE(quotes.empty() || quoteRegexStr.empty(), "StressTestScenarioData: 'Shift' node "
            "cannot specify both 'Quotes' and 'QuoteRegex' for " << curveType << " " << curveName);

        ext::optional<ShiftType> shiftType;
        if (XMLNode* shiftTypeNode = XMLUtils::getChildNode(shiftNode, "ShiftType"); shiftTypeNode)
            shiftType = parseShiftType(XMLUtils::getNodeValue(shiftTypeNode));
        QL_REQUIRE(cspd->shiftType || shiftType, "StressTestScenarioData: 'Shift' node does not specify a "
            "'ShiftType' for " << curveType << " " << curveName << " and there is no default provided.");

        Real shift = XMLUtils::getChildValueAsDouble(shiftNode, "Shift", true);

        if (!quoteRegexStr.empty())
            cspd->shifts.emplace_back(quoteRegexStr, shift, shiftType);
        else if (!quotes.empty())
            cspd->shifts.emplace_back(set<string>(quotes.begin(), quotes.end()), shift, shiftType);
        else
            cspd->shifts.emplace_back(shift, shiftType);
    }

    // Create the enclosing CurveShiftData, add the CurveShiftParData and populate any linked curves.
    auto data = ext::make_shared<CurveShiftData>();
    data->parData = cspd;
    ore::analytics::populateLinkedCurves(curveNode, curveName, data->linkedCurves, linkedCurveToParentCurve_);

    return data;
}

void StressTestScenarioData::validate(const vector<StressTestData>& data) {
    for (const auto& datum : data)
        validate(datum);
}

void StressTestScenarioData::validate(const StressTestData& data) {

    auto recordAndValidateCurveShifts = [this](const auto& curveShifts, RFKT rfkt) {
        for (const auto& [name, shiftData] : curveShifts) {

            // No parent, i.e top level, curve should be a linked curve.
            QL_REQUIRE(!linkedCurveToParentCurve_.contains({ to_string(rfkt), name }),
                "StressTestScenarioData: parent curve " << rfkt << " " << name << " can't also be a linked curve.");

            if (shiftData->parData) {
                auto it = nonParShiftCurves_.find(rfkt);
                QL_REQUIRE(it == nonParShiftCurves_.end() || !it->second.contains(name),
                    "StressTestScenarioData: cannot specify par and non-par shifts for " << rfkt << " " << name);
                parShiftCurves_[rfkt].insert(name);
            } else {
                auto it = parShiftCurves_.find(rfkt);
                QL_REQUIRE(it == parShiftCurves_.end() || !it->second.contains(name),
                    "StressTestScenarioData: cannot specify par and non-par shifts for " << rfkt << " " << name);
                nonParShiftCurves_[rfkt].insert(name);
            }
        }
    };

    recordAndValidateCurveShifts(data.discountCurveShifts, RFKT::DiscountCurve);
    recordAndValidateCurveShifts(data.indexCurveShifts, RFKT::IndexCurve);
    recordAndValidateCurveShifts(data.yieldCurveShifts, RFKT::YieldCurve);
}

void StressTestScenarioData::populateLinkedCurves(const vector<StressTestData>& data) {
    for (const auto& datum : data)
        populateLinkedCurves(datum);
}

void StressTestScenarioData::populateLinkedCurves(const StressTestData& data) {

    auto updateLinkedCurves = [this](const auto& curveShifts, const string& curveType) {
        for (const auto& [name, shiftData] : curveShifts) {
            // Currently, linked curves are only used with par shifts, so we only process them if parData is present.
            if (shiftData->parData && !shiftData->linkedCurves.empty()) {
                for (const auto& linkedCurve : shiftData->linkedCurves) {
                    QL_REQUIRE(isValidLinkedCurveType(linkedCurve.first), "LinkedCurve " << linkedCurve.first << " "
                        << linkedCurve.second << " for " << curveType << " " << name << " is an invalid type.");
                    linkedCurveToParentCurve_[linkedCurve] = {curveType, name};
                }
            }
        }
    };

    updateLinkedCurves(data.discountCurveShifts, "DiscountCurve");
    updateLinkedCurves(data.indexCurveShifts, "IndexCurve");
    updateLinkedCurves(data.yieldCurveShifts, "YieldCurve");
}

} // namespace analytics
} // namespace ore
