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

#include <boost/algorithm/string/split.hpp>
#include <orea/scenario/shiftscenariogenerator.hpp>
#include <orea/scenario/simplescenariofactory.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/to_string.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

using ore::data::to_string;

namespace ore {
namespace analytics {

using RFType = RiskFactorKey::KeyType;

string ShiftScenarioGenerator::ScenarioDescription::keyName(RiskFactorKey key) const {
    string keyName;
    RiskFactorKey::KeyType keyType = key.keytype;
    if (keyType != RiskFactorKey::KeyType::IndexCurve)
        keyName = key.name;
    else {
        std::vector<string> tokens;
        boost::split(tokens, key.name, boost::is_any_of("-"));
        keyName = tokens[0];
    }

    boost::replace_all(keyName, "/", "\\/");

    std::ostringstream o;
    o << keyType << "/" << keyName;
    return o.str();
}
ShiftScenarioGenerator::ScenarioDescription::ScenarioDescription(const string& description) {

    // Expect string to be possibly three pieces delimited by ":"
    vector<string> tokens;
    boost::split(tokens, description, boost::is_any_of(":"));

    if (tokens.size() == 1 && tokens[0] == "Base") {
        type_ = ScenarioDescription::Type::Base;

        key1_ = RiskFactorKey();
        indexDesc1_ = "";

        key2_ = RiskFactorKey();
        indexDesc2_ = "";

    } else if (tokens.size() == 2 && (tokens[0] == "Up" || tokens[0] == "Down")) {
        type_ = tokens[0] == "Up" ? ScenarioDescription::Type::Up : ScenarioDescription::Type::Down;

        auto temp = QuantExt::deconstructFactor(tokens[1]);
        key1_ = temp.first;
        indexDesc1_ = temp.second;

        key2_ = RiskFactorKey();
        indexDesc2_ = "";

    } else if (tokens.size() == 3 && tokens[0] == "Cross") {
        type_ = ScenarioDescription::Type::Cross;

        auto temp = QuantExt::deconstructFactor(tokens[1]);
        key1_ = temp.first;
        indexDesc1_ = temp.second;

        temp = QuantExt::deconstructFactor(tokens[2]);
        key2_ = temp.first;
        indexDesc2_ = temp.second;

    } else {
        QL_FAIL("Could not construct ScenarioDescription from string '" << description << "'");
    }
}

string ShiftScenarioGenerator::ScenarioDescription::typeString() const {
    if (type_ == ScenarioDescription::Type::Base)
        return "Base";
    else if (type_ == ScenarioDescription::Type::Up)
        return "Up";
    else if (type_ == ScenarioDescription::Type::Down)
        return "Down";
    else if (type_ == ScenarioDescription::Type::Cross)
        return "Cross";
    else if (type_ == ScenarioDescription::Type::Theta)
        return "Theta";
    else
        QL_FAIL("ScenarioDescription::Type not covered");
}
string ShiftScenarioGenerator::ScenarioDescription::factor1() const {
    ostringstream o;
    if (key1_ != RiskFactorKey()) {
        o << key1_;
        o << "/" << indexDesc1_;
        return o.str();
    }
    return "";
}
string ShiftScenarioGenerator::ScenarioDescription::factor2() const {
    ostringstream o;
    if (key2_ != RiskFactorKey()) {
        o << key2_;
        o << "/" << indexDesc2_;
        return o.str();
    }
    return "";
}

string ShiftScenarioGenerator::ScenarioDescription::factors() const {
    string result = factor1();
    if (factor2() != "")
        result += ":" + factor2();
    return result;
}

ShiftScenarioGenerator::ShiftScenarioGenerator(const QuantLib::ext::shared_ptr<Scenario>& baseScenario,
                                               const QuantLib::ext::shared_ptr<ScenarioSimMarketParameters>& simMarketData,
                                               const QuantLib::ext::weak_ptr<ScenarioSimMarket>& simMarket)
  : baseScenario_(baseScenario), simMarketData_(simMarketData), simMarket_(simMarket), counter_(0) {
    QL_REQUIRE(baseScenario_ != NULL, "ShiftScenarioGenerator: baseScenario is null");
    QL_REQUIRE(simMarketData_ != NULL, "ShiftScenarioGenerator: simMarketData is null");
    scenarios_.push_back(baseScenario_);
    scenarioDescriptions_.push_back(ScenarioDescription(ScenarioDescription::Type::Base));
}

QuantLib::ext::shared_ptr<Scenario> ShiftScenarioGenerator::next(const Date& d) {
    QL_REQUIRE(counter_ < scenarios_.size(), "scenario vector size " << scenarios_.size() << " exceeded");
    return scenarios_[counter_++];
}

ostream& operator<<(ostream& out, const ShiftScenarioGenerator::ScenarioDescription& scenarioDescription) {
    out << scenarioDescription.typeString();
    if (scenarioDescription.factor1() != "")
        out << ":" << scenarioDescription.factor1();
    if (scenarioDescription.factor2() != "")
        out << ":" << scenarioDescription.factor2();
    return out;
}

void ShiftScenarioGenerator::applyShift(Size j, Real shiftSize, bool up, ShiftType shiftType,
                                        const vector<Time>& tenors, const vector<Real>& values,
                                        const vector<Real>& times, vector<Real>& shiftedValues, bool initialise) {

    QL_REQUIRE(j < tenors.size(), "index j out of range");
    QL_REQUIRE(times.size() == values.size(), "vector size mismatch");
    QL_REQUIRE(shiftedValues.size() == values.size(), "shifted values vector size does not match input");

    Time t1 = tenors[j];

    if (initialise) {
        for (Size i = 0; i < values.size(); ++i)
            shiftedValues[i] = values[i];
    }

    if (tenors.size() == 1) { // single shift tenor means parallel shift
        Real w = up ? 1.0 : -1.0;
        for (Size k = 0; k < times.size(); k++) {
            if (shiftType == ShiftType::EqualTo) {
                Real shiftDiff = shiftSize - shiftedValues[k];
                shiftedValues[k] += w * shiftDiff;
            }
            else if (shiftType == ShiftType::Absolute)
                shiftedValues[k] += w * shiftSize;
            else
                shiftedValues[k] += values[k] * (w * shiftSize);
        }
    } else if (j == 0) { // first shift tenor, flat extrapolation to the left
        Time t2 = tenors[j + 1];
        for (Size k = 0; k < times.size(); k++) {
            Real w = 0.0;
            if (times[k] <= t1) // full shift
                w = 1.0;
            else if (times[k] <= t2) // linear interpolation in t1 < times[k] < t2
                w = (t2 - times[k]) / (t2 - t1);
            if (!up)
                w *= -1.0;
            if (shiftType == ShiftType::EqualTo) {
                Real shiftDiff = shiftSize - shiftedValues[k];
                shiftedValues[k] += w * shiftDiff;
            }
            else if (shiftType == ShiftType::Absolute)
                shiftedValues[k] += w * shiftSize;
            else
                shiftedValues[k] += values[k] * (w * shiftSize);
        }
    } else if (j == tenors.size() - 1) { // last shift tenor, flat extrapolation to the right
        Time t0 = tenors[j - 1];
        for (Size k = 0; k < times.size(); k++) {
            Real w = 0.0;
            if (times[k] >= t0 && times[k] <= t1) // linear interpolation in t0 < times[k] < t1
                w = (times[k] - t0) / (t1 - t0);
            else if (times[k] > t1) // full shift
                w = 1.0;
            if (!up)
                w *= -1.0;
            if (shiftType == ShiftType::EqualTo) {
                Real shiftDiff = shiftSize - shiftedValues[k];
                shiftedValues[k] += w * shiftDiff;
            }
            else if (shiftType == ShiftType::Absolute)
                shiftedValues[k] += w * shiftSize;
            else
                shiftedValues[k] += values[k] * (w * shiftSize);
        }
    } else { // intermediate shift tenor
        Time t0 = tenors[j - 1];
        Time t2 = tenors[j + 1];
        for (Size k = 0; k < times.size(); k++) {
            Real w = 0.0;
            if (times[k] >= t0 && times[k] <= t1) // linear interpolation in t0 < times[k] < t1
                w = (times[k] - t0) / (t1 - t0);
            else if (times[k] > t1 && times[k] <= t2) // linear interpolation in t1 < times[k] < t2
                w = (t2 - times[k]) / (t2 - t1);
            if (!up)
                w *= -1.0;
            if (shiftType == ShiftType::EqualTo) {
                Real shiftDiff = shiftSize - shiftedValues[k];
                shiftedValues[k] += w * shiftDiff;
            }
            else if (shiftType == ShiftType::Absolute)
                shiftedValues[k] += w * shiftSize;
            else
                shiftedValues[k] += values[k] * (w * shiftSize);
        }
    }
}

void ShiftScenarioGenerator::applyShift(const vector<Size>& js, Real shiftSize, bool up, ShiftType shiftType,
                                        const vector<Time>& tenors, const vector<Real>& values,
                                        const vector<Time>& times, vector<Real>& shiftedValues, bool initialise) {

    QL_REQUIRE(!js.empty(), "applyShift: at least one tenor point index required");

    if (js.size() == 1)
        return applyShift(js.front(), shiftSize, up, shiftType, tenors, values, times, shiftedValues, initialise);

    Size loIdx = js.front();
    Size hiIdx = js.back();
    QL_REQUIRE(hiIdx < tenors.size(), "index out of range");
    QL_REQUIRE(times.size() == values.size(), "vector size mismatch");
    QL_REQUIRE(shiftedValues.size() == values.size(), "shifted values vector size does not match input");

    QL_REQUIRE(hiIdx - loIdx + 1 == js.size(), "applyShift: tenor point indices must be contiguous");
    for (Size i = 0; i < js.size(); ++i)
        QL_REQUIRE(js[i] == loIdx + i, "applyShift: tenor point indices must be sorted and contiguous");

    if (initialise) {
        for (Size i = 0; i < values.size(); ++i)
            shiftedValues[i] = values[i];
    }

    // Apply full weight between the group's first and last members, tapering only towards the
    // immediately neighbouring non-member tenor.
    Time tLo = tenors[loIdx];
    Time tHi = tenors[hiIdx];
    bool hasLeftNeighbor = loIdx > 0;
    bool hasRightNeighbor = hiIdx < tenors.size() - 1;
    Time tPrev = hasLeftNeighbor ? tenors[loIdx - 1] : Time();
    Time tNext = hasRightNeighbor ? tenors[hiIdx + 1] : Time();
    bool leftTaperDegenerate = hasLeftNeighbor && close_enough(tLo, tPrev);
    bool rightTaperDegenerate = hasRightNeighbor && close_enough(tHi, tNext);

    for (Size k = 0; k < times.size(); k++) {
        Real w = 0.0;
        if (times[k] >= tLo && times[k] <= tHi)
            w = 1.0;
        else if (times[k] < tLo) {
            if (!hasLeftNeighbor) // flat extrapolation to the left
                w = 1.0;
            else if (leftTaperDegenerate)
                w = 1.0;
            else if (times[k] >= tPrev) // linear interpolation in tPrev < times[k] < tLo
                w = (times[k] - tPrev) / (tLo - tPrev);
        } else { // times[k] > tHi
            if (!hasRightNeighbor) // flat extrapolation to the right
                w = 1.0;
            else if (rightTaperDegenerate)
                w = 1.0;
            else if (times[k] <= tNext) // linear interpolation in tHi < times[k] < tNext
                w = (tNext - times[k]) / (tNext - tHi);
        }
        if (!up)
            w *= -1.0;
        if (shiftType == ShiftType::EqualTo) {
            Real shiftDiff = shiftSize - shiftedValues[k];
            shiftedValues[k] += w * shiftDiff;
        } else if (shiftType == ShiftType::Absolute)
            shiftedValues[k] += w * shiftSize;
        else
            shiftedValues[k] += values[k] * (w * shiftSize);
    }
}

void ShiftScenarioGenerator::applyShift(Size i, Size j, Real shiftSize, bool up, ShiftType shiftType,
                                        const vector<Time>& shiftX, const vector<Time>& shiftY,
                                        const vector<Time>& dataX, const vector<Time>& dataY,
                                        const vector<vector<Real>>& data, vector<vector<Real>>& shiftedData,
                                        bool initialise) {
    QL_REQUIRE(shiftX.size() >= 1 && shiftY.size() >= 1, "shift vector size >= 1 required");
    QL_REQUIRE(i < shiftX.size(), "index i out of range");
    QL_REQUIRE(j < shiftY.size(), "index j out of range");

    // initialise the shifted data
    if (initialise) {
        for (Size k = 0; k < dataX.size(); ++k) {
            for (Size l = 0; l < dataY.size(); ++l)
                shiftedData[k][l] = data[k][l];
        }
    }

    // single shift point means parallel shift
    if (shiftX.size() == 1 && shiftY.size() == 1) {
        Real w = up ? 1.0 : -1.0;
        for (Size k = 0; k < dataX.size(); ++k) {
            for (Size l = 0; l < dataY.size(); ++l) {
                if (shiftType == ShiftType::EqualTo) {
                    Real shiftDiff = shiftSize - shiftedData[k][l];
                    shiftedData[k][l] += w * shiftDiff;
                }
                else if (shiftType == ShiftType::Absolute)
                    shiftedData[k][l] += w * shiftSize;
                else
                    shiftedData[k][l] += data[k][l] * (w * shiftSize);
            }
        }
        return;
    }

    Size iMax = shiftX.size() - 1;
    Size jMax = shiftY.size() - 1;
    Real tx = shiftX[i];
    Real ty = shiftY[j];
    Real tx1 = i > 0 ? shiftX[i - 1] : QL_MAX_REAL;
    Real ty1 = j > 0 ? shiftY[j - 1] : QL_MAX_REAL;
    Real tx2 = i < iMax ? shiftX[i + 1] : -QL_MAX_REAL;
    Real ty2 = j < jMax ? shiftY[j + 1] : -QL_MAX_REAL;

    for (Size ix = 0; ix < dataX.size(); ++ix) {
        Real x = dataX[ix];
        for (Size iy = 0; iy < dataY.size(); ++iy) {
            Real y = dataY[iy];
            Real wx = 0.0;
            Real wy = 0.0;
            if (x >= tx && x <= tx2 && y >= ty && y <= ty2) {
                wx = (tx2 - x) / (tx2 - tx);
                wy = (ty2 - y) / (ty2 - ty);
            } else if (x >= tx && x <= tx2 && y >= ty1 && y <= ty) {
                wx = (tx2 - x) / (tx2 - tx);
                wy = (y - ty1) / (ty - ty1);
            } else if (x >= tx1 && x <= tx && y >= ty1 && y <= ty) {
                wx = (x - tx1) / (tx - tx1);
                wy = (y - ty1) / (ty - ty1);
            } else if (x >= tx1 && x <= tx && y >= ty && y <= ty2) {
                wx = (x - tx1) / (tx - tx1);
                wy = (ty2 - y) / (ty2 - ty);
            } else if ((x <= tx && i == 0 && y < ty && j == 0) || (x <= tx && i == 0 && y >= ty && j == jMax) ||
                       (x >= tx && i == iMax && y >= ty && j == jMax) || (x >= tx && i == iMax && y < ty && j == 0)) {
                wx = 1.0;
                wy = 1.0;
            } else if (((x <= tx && i == 0) || (x >= tx && i == iMax)) && y >= ty1 && y <= ty) {
                wx = 1.0;
                wy = (y - ty1) / (ty - ty1);
            } else if (((x <= tx && i == 0) || (x >= tx && i == iMax)) && y >= ty && y <= ty2) {
                wx = 1.0;
                wy = (ty2 - y) / (ty2 - ty);
            } else if (x >= tx1 && x <= tx && ((y < ty && j == 0) || (y >= ty && j == jMax))) {
                wx = (x - tx1) / (tx - tx1);
                wy = 1.0;
            } else if (x >= tx && x <= tx2 && ((y < ty && j == 0) || (y >= ty && j == jMax))) {
                wx = (tx2 - x) / (tx2 - tx);
                wy = 1.0;
            }
            QL_REQUIRE(wx >= 0.0 && wx <= 1.0, "wx out of range");
            QL_REQUIRE(wy >= 0.0 && wy <= 1.0, "wy out of range");

            Real w = up ? 1.0 : -1.0;
            if (shiftType == ShiftType::EqualTo) {
                Real shiftDiff = shiftSize - shiftedData[ix][iy];
                shiftedData[ix][iy] += w * wx * wy * shiftDiff;
            }
            else if (shiftType == ShiftType::Absolute)
                shiftedData[ix][iy] += w * wx * wy * shiftSize;
            else
                shiftedData[ix][iy] += data[ix][iy] * (w * wx * wy * shiftSize);
        }
    }
}

Real ShiftScenarioGenerator::applyShift(Real baseValue, bool up, ShiftType shiftType, Real shiftValue) const {

    if (shiftType == ShiftType::Absolute)
        return up ? baseValue + shiftValue : baseValue - shiftValue;

    if (shiftType == ShiftType::Relative)
        return up ? baseValue * (1.0 + shiftValue) : baseValue * (1.0 - shiftValue);

    if (shiftType == ShiftType::EqualTo)
        return up ? shiftValue : baseValue - (shiftValue - baseValue);

    QL_FAIL("ShiftScenarioGenerator: shift type (" << static_cast<int>(shiftType) << ") not recognised.");
}

DayCounter ShiftScenarioGenerator::getDayCounter(RiskFactorKey::KeyType rfType, const string& rfName) const {

    try {
        // We keep the behaviour from the original code that failure to lock simMarket_ is caught, a warning issued and 
        // ACT/365F is used. This is questionable. Should we just not fail if simMarket_ cannot be locked.
        auto simMarket = simMarket_.lock();
        QL_REQUIRE(simMarket, "Internal error: could not lock simMarket. Contact dev.");

        switch (rfType) {
        case RFType::DiscountCurve:
            return simMarket->discountCurve(rfName)->dayCounter();

        case RFType::IndexCurve:
            return simMarket->iborIndex(rfName)->forwardingTermStructure()->dayCounter();

        case RFType::YieldCurve:
            return simMarket->yieldCurve(rfName)->dayCounter();

        case RFType::DividendYield:
            return simMarket->equityDividendCurve(rfName)->dayCounter();

        default:
            return Actual365Fixed();
        }
    } catch (const std::exception& e) {
        WLOG("Day counter lookup in simulation market failed for risk factor name " << rfName << " of type " << rfType
            << " with error: " << e.what() << ". We continue with the default of A365F.");

        return Actual365Fixed();
    }
}

ShiftScenarioLoaderGenerator::ShiftScenarioLoaderGenerator(
    const QuantLib::ext::shared_ptr<ScenarioReader>& scenarioReader,
    const QuantLib::ext::shared_ptr<Scenario>& baseScenario,
    const QuantLib::ext::shared_ptr<ScenarioSimMarketParameters>& simMarketData,
    const QuantLib::ext::weak_ptr<ScenarioSimMarket>& simMarket)
    : ShiftScenarioGenerator(baseScenario, simMarketData, simMarket), scenarioReader_(scenarioReader) {
    while (scenarioReader->next()) {
        auto scenario = scenarioReader->scenario();
        if (scenario->label() == "BASE") {
            baseScenario_ = scenario;
            continue; // skip base scenario, already added
        }
        scenarios_.push_back(scenario);
    }
}

} // namespace analytics
} // namespace ore
