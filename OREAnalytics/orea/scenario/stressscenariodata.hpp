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

/*! \file scenario/stressscenariodata.hpp
    \brief A class to hold the parametrisation for building sensitivity scenarios
    \ingroup scenario
*/

#pragma once

#include <orea/scenario/scenario.hpp>
#include <orea/scenario/scenariocurvepillar.hpp>
#include <orea/scenario/scenariodatautilities.hpp>
#include <ored/utilities/xmlutils.hpp>

#include <qle/termstructures/dynamicstype.hpp>

#include <boost/variant.hpp>
#include <regex>
#include <set>

namespace ore {
namespace analytics {
using namespace QuantLib;
using ore::data::XMLNode;
using ore::data::XMLSerializable;
using ore::data::XMLUtils;
using std::map;
using std::pair;
using std::string;
using std::vector;

//! Description of sensitivity shift scenarios
/*! \ingroup scenario
 */
class StressTestScenarioData : public XMLSerializable {
public:

    // If neither quoteNames nor quoteRegex is given, the shift is applied to all quotes of the curve.
    struct ParShift {
        ParShift(QuantLib::Real shift, QuantLib::ext::optional<ShiftType> shiftType = QuantLib::ext::nullopt)
            : shift(shift), shiftType(std::move(shiftType)) {}
        ParShift(std::string quoteRegexStr, QuantLib::Real shift,
            QuantLib::ext::optional<ShiftType> shiftType = QuantLib::ext::nullopt);
        ParShift(std::set<std::string> quotes, QuantLib::Real shift,
            QuantLib::ext::optional<ShiftType> shiftType = QuantLib::ext::nullopt)
            : quotes(std::move(quotes)), shift(shift), shiftType(std::move(shiftType)) {}

        // Give an explicit list of quote names.
        std::set<std::string> quotes;
        // A regex to match quotes.
        std::string quoteRegexStr;
        QuantLib::ext::optional<std::regex> quoteRegex;
        // Shift value.
        QuantLib::Real shift = 0.0;
        // An optional shift type, if not given the default from the parent CurveShiftParData is used.
        QuantLib::ext::optional<ShiftType> shiftType;

        // Check if this ParShift applies to the given quote name.
        bool appliesToQuote(const std::string& quoteName) const;
    };

    struct CurveShiftParData {
        // The curve config ID of the curve in the original market.
        std::string curveId;
        // The curve config ID in the new par curve configuration if one is provided.
        // It is generally the same as `curveId` but there is the flexibility to have a curve ID.
        std::string parCurveId;
        // Optional default inherited by ParShift entries.
        QuantLib::ext::optional<ShiftType> shiftType;
        // The list of shifts applying to different blocks of par rates in the curve.
        std::vector<ParShift> shifts;

        // Get the shift details for a given quote name. If no shift is found, return an invalid ShiftDetails.
        ShiftDetails getShift(const std::string& quoteName) const;
    };

    struct CurveShiftData {
        ShiftType shiftType = ShiftType::Absolute;
        bool shiftingZeros = true;
        vector<Real> shifts;
        vector<ScenarioCurvePillar> shiftTenors;
        // Linked curve concept only currently applies for yield curves with direct par shifts.
        std::set<LinkedCurveId> linkedCurves;
        // Optional par shift data for direct par configuration.
        // If provided, all configuration is taken from it and the other members of this struct are ignored.
        QuantLib::ext::shared_ptr<CurveShiftParData> parData;
    };

    struct SpotShiftData {
        ShiftType shiftType;
        Real shiftSize;
    };

    struct VolShiftData {
        ShiftType shiftType;
        vector<Period> shiftExpiries;
        vector<Real> shifts; 
    };

    struct FXVolShiftData {

        enum class AtmShiftMode {
            Explicit,   // Shifts are given, if only one shift is given perform parallel shift
            Unadjusted, // Shift only one pillar and leave other unadjusted
            Weighted    // Shift for one pillar given, derive the other shifts from given weights by shift_t = shift_ref *
                        // w_t / w_ref
        };
        ShiftType shiftType;
        vector<Period> shiftExpiries;
        vector<Real> shifts;
        vector<Period> weightTenors;
        vector<Real> weights;
        AtmShiftMode mode = AtmShiftMode::Explicit;
    };

    struct CapFloorVolShiftData {
        ShiftType shiftType;
        vector<Period> shiftExpiries;
        vector<double> shiftStrikes;
        std::map<Period, vector<Real>> shifts;
    };

    struct SwaptionVolShiftData {
        ShiftType shiftType;
        Real parallelShiftSize;
        vector<Period> shiftExpiries;
        vector<Period> shiftTerms;
        map<pair<Period, Period>, Real> shifts;
    };

    struct CommodityVolShiftData {
        ShiftType shiftType;
        vector<Period> shiftExpiries;
        vector<Real> shiftMoneyness;
        vector<Real> shifts;
    };

    struct IntradayPowerShiftData {
        ShiftType shiftType;
        vector<Period> shiftTenors;
        vector<Real> shifts;
    };

    struct StressTestData {
        string label;
        boost::variant<boost::blank, QuantLib::Date, QuantLib::Period> date;
        map<string, QuantLib::ext::shared_ptr<CurveShiftData>> discountCurveShifts;       // by currency code
        map<string, QuantLib::ext::shared_ptr<CurveShiftData>> indexCurveShifts;    // by index name
        map<string, QuantLib::ext::shared_ptr<CurveShiftData>> yieldCurveShifts;          // by yield curve name
        map<string, QuantLib::ext::shared_ptr<SpotShiftData>> fxShifts;             // by currency pair
        map<string, QuantLib::ext::shared_ptr<FXVolShiftData>> fxVolShifts;               // by currency pair
        map<string, QuantLib::ext::shared_ptr<SpotShiftData>> equityShifts;         // by equity
        map<string, QuantLib::ext::shared_ptr<VolShiftData>> equityVolShifts;             // by equity
        map<string, QuantLib::ext::shared_ptr<CurveShiftData>> commodityCurveShifts;       // by commodity
        map<string, QuantLib::ext::shared_ptr<IntradayPowerShiftData>> intradayPowerCurveShifts; // by intraday power curve
        map<string, QuantLib::ext::shared_ptr<CommodityVolShiftData>> commodityVolShifts;  // by commodity
        map<string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>> capVolShifts; // by currency
        map<string, QuantLib::ext::shared_ptr<SwaptionVolShiftData>> swaptionVolShifts;  // by currency
        map<string, QuantLib::ext::shared_ptr<SpotShiftData>> securitySpreadShifts;     // by bond/security
        map<string, QuantLib::ext::shared_ptr<SpotShiftData>> recoveryRateShifts;        // by underlying name
        map<string, QuantLib::ext::shared_ptr<CurveShiftData>> survivalProbabilityShifts; // by underlying name
        bool irCurveParShifts = false;
        bool irCapFloorParShifts = false;
        bool creditCurveParShifts = false;

        bool containsParShifts() const { return irCurveParShifts || irCapFloorParShifts || creditCurveParShifts; };

        void setDiscountCurveShift(std::string s, const QuantLib::ext::shared_ptr<CurveShiftData>& csd) {
            discountCurveShifts[s] = csd;
        }
        void setIndexCurveShift(std::string s, const QuantLib::ext::shared_ptr<CurveShiftData>& csd) {
            indexCurveShifts[s] = csd;
        }
        void setYieldCurveShifts(std::string s, const QuantLib::ext::shared_ptr<CurveShiftData>& csd) {
            yieldCurveShifts[s] = csd;
        }
        void setFxShift(std::string s, const QuantLib::ext::shared_ptr<StressTestScenarioData::SpotShiftData>& csd) { 
            fxShifts[s] = csd;
        }
        void setFxVolShift(std::string s, const QuantLib::ext::shared_ptr<StressTestScenarioData::FXVolShiftData>& csd) { 
            fxVolShifts[s] = csd;
        }
        void setEquityShift(std::string s,
                            const QuantLib::ext::shared_ptr<StressTestScenarioData::SpotShiftData>& csd) { 
            equityShifts[s] = csd;
        }
        void setEquityVolShift(std::string s,
                               const QuantLib::ext::shared_ptr<StressTestScenarioData::VolShiftData>& csd) { 
            equityVolShifts[s] = csd;
        }
        void setCommodityCurveShift(std::string s, const QuantLib::ext::shared_ptr<CurveShiftData>& ccsd) {
            commodityCurveShifts[s] = ccsd;
        }
        void setCommodityVolShift(std::string s,
                               const QuantLib::ext::shared_ptr<StressTestScenarioData::CommodityVolShiftData>& csd) { 
            commodityVolShifts[s] = csd;
        }
        void setIntradayPowerCurveShift(
            std::string s,
            const QuantLib::ext::shared_ptr<StressTestScenarioData::IntradayPowerShiftData>& csd) {
            intradayPowerCurveShifts[s] = csd;
        }
        void setCapVolShift(std::string s,
                            const QuantLib::ext::shared_ptr<StressTestScenarioData::CapFloorVolShiftData>& csd) {
            capVolShifts[s] = csd;
        }
        void setSwaptionVolShift(std::string s,
                                 const QuantLib::ext::shared_ptr<StressTestScenarioData::SwaptionVolShiftData>& csd) {
            swaptionVolShifts[s] = csd;
        }
        void setSecuritySpreadShift(std::string s,
                                    const QuantLib::ext::shared_ptr<StressTestScenarioData::SpotShiftData>& csd) {
            securitySpreadShifts[s] = csd;
        }
        void setRecoveryRateShift(std::string s,
                                  const QuantLib::ext::shared_ptr<StressTestScenarioData::SpotShiftData>& csd) {
            recoveryRateShifts[s] = csd;
        }
        void setSurvivalProbabilityShift(std::string s,
                                         const QuantLib::ext::shared_ptr<CurveShiftData>& csd) {
            survivalProbabilityShifts[s] = csd;
        }
        void setLabel(const std::string& l) { label = l; }

        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>> getDiscountCurveShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>> discounts;
            for (const auto& [k, v] : discountCurveShifts) {
                discounts.push_back(std::make_pair(k, v));
            }
            return discounts;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>> getIndexCurveShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>> csd;
            for (const auto& [k, v] : indexCurveShifts) {
                csd.push_back(std::make_pair(k, v));
            }
            return csd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>> getYieldCurveShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>> csd;
            for (const auto& [k, v] : yieldCurveShifts) {
                csd.push_back(std::make_pair(k, v));
            }
            return csd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<SpotShiftData>>> getFxShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<SpotShiftData>>> ssd;
            for (const auto& [k, v] : fxShifts) {
                ssd.push_back(std::make_pair(k, v));
            }
            return ssd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<FXVolShiftData>>> getFxVolShifts() const {
            std::vector < std::pair<std::string, QuantLib::ext::shared_ptr<FXVolShiftData>>> fvsd;
            for (const auto& [k, v] : fxVolShifts) {
                fvsd.push_back(std::make_pair(k, v));
            }
            return fvsd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<SpotShiftData>>> getEquityShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<SpotShiftData>>> ssd;
            for (const auto& [k, v] : equityShifts) {
                ssd.push_back(std::make_pair(k, v));
            }
            return ssd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<VolShiftData>>> getEquityVolShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<VolShiftData>>> vsd;
            for (const auto& [k, v] : equityVolShifts) {
                vsd.push_back(std::make_pair(k, v));
            }
            return vsd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>> getCommodityCurveShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>> csd;
            for (const auto& [k, v] : commodityCurveShifts) {
                csd.push_back(std::make_pair(k, v));
            }
            return csd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CommodityVolShiftData>>> getCommodityVolShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CommodityVolShiftData>>> vsd;
            for (const auto& [k, v] : commodityVolShifts) {
                vsd.push_back(std::make_pair(k, v));
            }
            return vsd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<IntradayPowerShiftData>>>
        getIntradayPowerCurveShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<IntradayPowerShiftData>>> ipsd;
            for (const auto& [k, v] : intradayPowerCurveShifts) {
                ipsd.push_back(std::make_pair(k, v));
            }
            return ipsd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>>>
        getCapVolShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>>> cfvsd;
            for (const auto& [k, v] : capVolShifts) {
                cfvsd.push_back(std::make_pair(k, v));
            }
            return cfvsd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<SwaptionVolShiftData>>>
        getSwaptionVolShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<SwaptionVolShiftData>>> svsd;
            for (const auto& [k, v] : swaptionVolShifts) {
                svsd.push_back(std::make_pair(k, v));
            }
            return svsd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<SpotShiftData>>> getSecuritySpreadShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<SpotShiftData>>> ssd;
            for (const auto& [k, v] : securitySpreadShifts) {
                ssd.push_back(std::make_pair(k, v));
            }
            return ssd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<SpotShiftData>>> getRecoveryRateShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<SpotShiftData>>> ssd;
            for (const auto& [k, v] : recoveryRateShifts) {
                ssd.push_back(std::make_pair(k, v));
            }
            return ssd;
        };
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>>
        getSurvivalProbabilityShifts() const {
            std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>> sps;
            for (const auto& [k, v] : survivalProbabilityShifts) {
                sps.push_back(std::make_pair(k, v));
            }
            return sps;
        };
        const std::string& getLabel() const { return label; };
    };

    //! Default constructor
    StressTestScenarioData() {}

    //! \name Inspectors
    //@{
    const vector<StressTestData>& data() const { return data_; }
    bool useSpreadedTermStructures() const { return useSpreadedTermStructures_; }

    bool hasScenarioWithParShifts() const {
        for (const auto& scenario : data_) {
            if (scenario.containsParShifts())
                return true;
        }
        return false;
    }

    //! Returns `true` if the test cases have any par curves.
    bool containsParCurves() const;

    bool withIrCurveParShifts() const {
        for (const auto& scenario : data_) {
            if (scenario.irCurveParShifts)
                return true;
        }
        return false;
    }

    bool withCreditCurveParShifts() const {
        for (const auto& scenario : data_) {
            if (scenario.creditCurveParShifts)
                return true;
        }
        return false;
    }

    bool withIrCapFloorParShifts() const {
        for (const auto& scenario : data_) {
            if (scenario.irCapFloorParShifts)
                return true;
        }
        return false;
    }
    //@}

    //! \name Setters
    //@{
    void setData(const vector<StressTestData>& data);
    void setData(const StressTestData& data);
    void clearData() { data_.clear(); }
    bool& useSpreadedTermStructures() { return useSpreadedTermStructures_; }
    //@}

    //! \name Serialisation
    //@{
    void fromXML(XMLNode* node) override;
    XMLNode* toXML(ore::data::XMLDocument& doc) const override;
    //@}

private:
    vector<StressTestData> data_;
    bool useSpreadedTermStructures_ = false;

    // A map from a linked curve to its parent curve e.g. { "IndexCurve", "USD-SOFR" } -> { "DiscountCurve", "USD" }
    std::map<LinkedCurveId, LinkedCurveId> linkedCurveToParentCurve_;

    // Keep track of the curves for which direct par shifts and non-par shifts have been added. If we have a par shift 
    // for a curve, all other shifts added for that curve in other test cases need to be par shifts also.
    std::map<RiskFactorKey::KeyType, std::set<std::string>> parShiftCurves_;
    std::map<RiskFactorKey::KeyType, std::set<std::string>> nonParShiftCurves_;

    // `containerName` is `DiscountCurves`, `IndexCurves` or `YieldCurves`.
    // `childName` is `DiscountCurve`, `IndexCurve` or `YieldCurve`.
    // `keyAttr` is `ccy`, `index` or `name`.
    // `rfKeyType` is the risk factor key `DiscountCurve`, `IndexCurve` or `YieldCurve`.
    // shiftDataMap is a reference to the map in a StressTestData instance to be populated.
    void yieldCurveShiftDataFromXML(ore::data::XMLNode* testCaseNode, const std::string& containerName,
        const std::string& childName, const std::string& keyAttr,
        std::map<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>& shiftDataMap);
    QuantLib::ext::shared_ptr<CurveShiftData> yieldCurveZeroShiftDataFromXML(ore::data::XMLNode* curveNode,
        const std::string& curveType, const std::string& curveName);
    QuantLib::ext::shared_ptr<CurveShiftData> yieldCurveParShiftDataFromXML(ore::data::XMLNode* curveNode,
        ore::data::XMLNode* parShiftNode, const std::string& curveType, const std::string& curveName);

    // Validation of stress test data.
    void validate(const vector<StressTestData>& data);
    void validate(const StressTestData& data);

    // Populate linked curves when adding new StressTestData.
    void populateLinkedCurves(const vector<StressTestData>& data);
    void populateLinkedCurves(const StressTestData& data);
};

} // namespace analytics
} // namespace ore
