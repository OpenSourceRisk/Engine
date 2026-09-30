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

/*! \file scenario/sensitivityscenariodata.hpp
    \brief A class to hold the parametrisation for building sensitivity scenarios
    \ingroup scenario
*/

#pragma once

#include <orea/scenario/scenario.hpp>
#include <orea/scenario/scenariocurvepillar.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/utilities/xmlutils.hpp>
#include <qle/termstructures/dynamicstype.hpp>

#include <regex>
#include <set>
#include <optional>

namespace ore {
namespace analytics {
using ore::data::XMLNode;
using ore::data::XMLSerializable;
using ore::data::XMLUtils;
using QuantLib::Period;
using QuantLib::Rate;
using std::map;
using std::pair;
using std::string;
using std::vector;
using std::set;

//! Description of sensitivity shift scenarios
/*! \ingroup scenario
 */
class SensitivityScenarioData : public XMLSerializable {
public:
    struct ShiftData {
        virtual ~ShiftData() {}

        // default shift size, type (Absolute, Relative) and scheme (Forward, Backward, Central)
        ShiftType shiftType = ShiftType::Absolute;
        QuantLib::Real shiftSize = 0.0;
        ShiftScheme shiftScheme = ShiftScheme::Forward;

        // product specific shift size, type, scheme
        map<string, ShiftType> keyedShiftType;
        map<string, QuantLib::Real> keyedShiftSize;
        map<string, ShiftScheme> keyedShiftScheme;

        // Simple methods to return the shift size, type and scheme for a given key.
        ShiftType getShiftType(const string& key) const;
        QuantLib::Real getShiftSize(const string& key) const;
        ShiftScheme getShiftScheme(const string& key) const;
    };

    struct CurveShiftData : ShiftData {
        CurveShiftData() : ShiftData() {}
        CurveShiftData(const ShiftData& d) : ShiftData(d) {}
        virtual ~CurveShiftData() {}
        vector<ScenarioCurvePillar> shiftTenors;
        // Linked curve concept only currently applies for yield curves with direct par shifts.
        // Linked curve is identified by a pair of strings, first is the curve type and second the curve key.
        using CurveId = std::pair<std::string, std::string>;
        std::set<CurveId> linkedCurves;
    };

    //! Commodity curve shift data. An optional fixing calendar and business day convention allow
    //! configured shift tenors that fall on the same fixing date (e.g. weekend delivery pillars fixed
    //! on the preceding business day) to be combined into one fixing-calendar bucket. Absence of a
    //! configured calendar preserves existing (unbucketed) scenario generation.
    struct CommodityCurveShiftData : CurveShiftData {
        CommodityCurveShiftData() : CurveShiftData() {}
        CommodityCurveShiftData(const CurveShiftData& d) : CurveShiftData(d) {}
        std::optional<QuantLib::Calendar> fixingCalendar;
        QuantLib::BusinessDayConvention fixingConvention = QuantLib::Preceding;
    };

    // Have and own data type, later add shape profile buckets, at moment
    // parallel shift off the intraday shape
    struct IntradayPowerShiftData : ShiftData {
        IntradayPowerShiftData() : ShiftData() {}
        IntradayPowerShiftData(const ShiftData& d) : ShiftData(d) {}
        vector<Period> shiftTenors;
    };

    using SpotShiftData = ShiftData;

    struct CdsVolShiftData : ShiftData {
        CdsVolShiftData() : ShiftData() {}
        CdsVolShiftData(const ShiftData& d) : ShiftData(d) {}
        string ccy;
        vector<Period> shiftExpiries;
    };

    struct BaseCorrelationShiftData : ShiftData {
        BaseCorrelationShiftData() : ShiftData() {}
        BaseCorrelationShiftData(const ShiftData& d) : ShiftData(d) {}
        vector<Period> shiftTerms;
        vector<QuantLib::Real> shiftLossLevels;
        string indexName;
    };

    struct VolShiftData : ShiftData {
        VolShiftData() : shiftStrikes({0.0}), isRelative(false) {}
        VolShiftData(const ShiftData& d) : ShiftData(d), shiftStrikes({0.0}), isRelative(false) {}
        vector<Period> shiftExpiries;
        vector<QuantLib::Real> shiftStrikes;
        bool isRelative;
    };

    struct CapFloorVolShiftData : VolShiftData {
        CapFloorVolShiftData() : VolShiftData() {}
        CapFloorVolShiftData(const VolShiftData& d) : VolShiftData(d) {}
        string indexName;
    };

    struct GenericYieldVolShiftData : VolShiftData {
        GenericYieldVolShiftData() : VolShiftData() {}
        GenericYieldVolShiftData(const VolShiftData& d) : VolShiftData(d) {}
        vector<Period> shiftTerms;
    };

    struct CurveShiftParData : CurveShiftData {
        CurveShiftParData() : CurveShiftData() {}
        CurveShiftParData(const CurveShiftData& c) : CurveShiftData(c) {}
        vector<string> parInstruments;
        bool parInstrumentSingleCurve = true;

        // Allows direct specification of discount curve if parInstrumentSingleCurve is false
        // If not given, we default to old behaviour of using the market's discount curve for
        // that currency. This string will be an index name that is searched for in the market.
        std::string discountCurve;

        // Allow specification of the other currency when creating cross currency basis swap
        // par instruments for discount curves. If left empty, we take the base currency of the
        // run as the other leg's currency.
        std::string otherCurrency;

        map<string, string> parInstrumentConventions;
    };

    // Structs for configuring direct par instrument quotes as opposed to par via par conversion.
    struct ParDefinition : ShiftData {
        ParDefinition(std::string quoteRegexStr, QuantLib::ext::optional<std::string> name = QuantLib::ext::nullopt);
        ParDefinition(std::set<std::string> quotes, QuantLib::ext::optional<std::string> name = QuantLib::ext::nullopt)
            : quotes(std::move(quotes)), name(std::move(name)) {}

        // Check if this ParDefinition applies to the given quote name.
        bool appliesToQuote(const std::string& quoteName) const;

        std::string quoteRegexStr;
        std::set<std::string> quotes;
        QuantLib::ext::optional<std::regex> quoteRegex;
        // Optional name for logging and diagnostic purposes.
        QuantLib::ext::optional<std::string> name;
    };

    struct ShiftDetails {
        ShiftType type = ShiftType::Absolute;
        QuantLib::Real value = 0.0;
        bool valid = false;
    };

    struct CurveShiftDirectParData : CurveShiftData {

        using ParDefinitions = std::vector<ParDefinition>;
        using Groupings = std::map<std::string, ParDefinitions>;

        CurveShiftDirectParData(std::string curveId, std::string parCurveId = "", Groupings groupings = {});

        void validate() const;
        bool isPointwise() const;
        ShiftDetails getShift(const std::string& quoteName, const std::string& shiftKey,
            const std::string& groupName = "") const;
        ShiftDetails getShift(const std::string& quoteName, const std::string& shiftKey,
            const ParDefinitions& defns, const std::string& groupName = "") const;

        // The curve config ID of the curve in the original market.
        std::string curveId;
        // The curve config ID in the new par curve configuration if one is provided.
        // It is generally the same as `curveId` but there is the flexibility to have a curve ID.
        std::string parCurveId;
        Groupings groupings;
    };
    // End of structs for direct par configuration.

    struct CapFloorVolShiftParData : CapFloorVolShiftData {
        CapFloorVolShiftParData() : CapFloorVolShiftData() {}
        CapFloorVolShiftParData(const CapFloorVolShiftData& c) : CapFloorVolShiftData(c) {}
        vector<string> parInstruments;
        bool parInstrumentSingleCurve = true;

        // Allows direct specification of discount curve
        // If not given, we default to old behaviour of using the market's discount curve for
        // that currency. This string will be an index name that is searched for in the market.
        std::string discountCurve;
        std::optional<Period> rateComputationPeriod;
        map<string, string> parInstrumentConventions;
    };

    //! Default constructor
    SensitivityScenarioData(bool parConversion = true, std::string parConversionExcludeFixings = ".*",
                            ore::data::ParConversionMatrixRegularisation parConversionMatrixRegularisation =
                                ore::data::ParConversionMatrixRegularisation::Silent)
        : computeGamma_(true), thetaPeriod_(Period()), useSpreadedTermStructures_(false), parConversion_(parConversion),
          parConversionExcludeFixings_(parConversionExcludeFixings),
          parConversionMatrixRegularisation_(parConversionMatrixRegularisation), directPar_(false) {}

    //! \name Inspectors
    //@{
    const map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& discountCurveShiftData() const {
        return discountCurveShiftData_;
    }
    const map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& indexCurveShiftData() const { return indexCurveShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& yieldCurveShiftData() const { return yieldCurveShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<SpotShiftData>>& fxShiftData() const { return fxShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>>& capFloorVolShiftData() const {
        return capFloorVolShiftData_;
    }
    const map<string, QuantLib::ext::shared_ptr<GenericYieldVolShiftData>>& swaptionVolShiftData() const { return swaptionVolShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<GenericYieldVolShiftData>>& yieldVolShiftData() const { return yieldVolShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<VolShiftData>>& fxVolShiftData() const { return fxVolShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<CdsVolShiftData>>& cdsVolShiftData() const { return cdsVolShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<BaseCorrelationShiftData>>& baseCorrelationShiftData() const { return baseCorrelationShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& zeroInflationCurveShiftData() const {
        return zeroInflationCurveShiftData_;
    }
    const map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& yoyInflationCurveShiftData() const {
        return yoyInflationCurveShiftData_;
    }
    const map<string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>>& yoyInflationCapFloorVolShiftData() const {
        return yoyInflationCapFloorVolShiftData_;
    }
    const map<string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>>& zeroInflationCapFloorVolShiftData() const {
        return zeroInflationCapFloorVolShiftData_;
    }
    const map<string, string>& creditCcys() const { return creditCcys_; }
    const map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& creditCurveShiftData() const { return creditCurveShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<SpotShiftData>>& equityShiftData() const { return equityShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<VolShiftData>>& equityVolShiftData() const { return equityVolShiftData_; }
    const map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& dividendYieldShiftData() const {
        return dividendYieldShiftData_;
    }
    const map<string, string>& commodityCurrencies() const { return commodityCurrencies_; }
    const map<string, QuantLib::ext::shared_ptr<CommodityCurveShiftData>>& commodityCurveShiftData() const {
        return commodityCurveShiftData_;
    }
    const map<string, QuantLib::ext::shared_ptr<IntradayPowerShiftData>>& intradayPowerCurveShiftData() const {
        return intradayPowerCurveShiftData_;
    }
    const map<string, QuantLib::ext::shared_ptr<VolShiftData>>& commodityVolShiftData() const {
        return commodityVolShiftData_;
    }
    const map<string, QuantLib::ext::shared_ptr<VolShiftData>>& correlationShiftData() const {
        return correlationShiftData_;
    }
    const map<string, QuantLib::ext::shared_ptr<SpotShiftData>>& securityShiftData() const { return securityShiftData_; }

    const map<string, QuantLib::ext::shared_ptr<VolShiftData>>& bondFutureVolShiftData() const {
        return bondFutureVolShiftData_;
    }

    const vector<pair<string, string>>& crossGammaFilter() const { return crossGammaFilter_; }
    const bool computeGamma() const { return computeGamma_; }
    const QuantLib::Period& thetaPeriod() const { return thetaPeriod_; }
    const bool useSpreadedTermStructures() const { return useSpreadedTermStructures_; }

    //! Give back the shift data for the given risk factor type, \p keyType, with the given \p name
    const ShiftData& shiftData(const ore::analytics::RiskFactorKey::KeyType& keyType, const std::string& name) const;

    const set<ore::analytics::RiskFactorKey::KeyType>& parConversionExcludes() const { return parConversionExcludes_; }
    const std::string& parConversionExcludeFixings() const { return parConversionExcludeFixings_; }
    ore::data::ParConversionMatrixRegularisation parConversionMatrixRegularisation() const { return parConversionMatrixRegularisation_; }
    bool parConversion() const { return parConversion_; }
    bool directPar() const { return directPar_; }
    //@}

    //! \name Setters
    //@{
    bool& parConversion() { return parConversion_; }

    map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& discountCurveShiftData() { return discountCurveShiftData_; }
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& indexCurveShiftData() { return indexCurveShiftData_; }
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& yieldCurveShiftData() { return yieldCurveShiftData_; }
    map<string, QuantLib::ext::shared_ptr<SpotShiftData>>& fxShiftData() { return fxShiftData_; }
    map<string, QuantLib::ext::shared_ptr<GenericYieldVolShiftData>>& swaptionVolShiftData() { return swaptionVolShiftData_; }
    map<string, QuantLib::ext::shared_ptr<GenericYieldVolShiftData>>& yieldVolShiftData() { return yieldVolShiftData_; }
    map<string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>>& capFloorVolShiftData() { return capFloorVolShiftData_; }
    map<string, QuantLib::ext::shared_ptr<VolShiftData>>& fxVolShiftData() { return fxVolShiftData_; }
    map<string, QuantLib::ext::shared_ptr<CdsVolShiftData>>& cdsVolShiftData() { return cdsVolShiftData_; }
    map<string, QuantLib::ext::shared_ptr<BaseCorrelationShiftData>>& baseCorrelationShiftData() { return baseCorrelationShiftData_; }
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& zeroInflationCurveShiftData() {
        return zeroInflationCurveShiftData_;
    }
    map<string, string>& creditCcys() { return creditCcys_; }
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& creditCurveShiftData() { return creditCurveShiftData_; }
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& yoyInflationCurveShiftData() { return yoyInflationCurveShiftData_; }
    map<string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>>& yoyInflationCapFloorVolShiftData() {
        return yoyInflationCapFloorVolShiftData_;
    }
    map<string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>>& zeroInflationCapFloorVolShiftData() {
        return zeroInflationCapFloorVolShiftData_;
    }
    map<string, QuantLib::ext::shared_ptr<SpotShiftData>>& equityShiftData() { return equityShiftData_; }
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>>& dividendYieldShiftData() { return dividendYieldShiftData_; }
    map<string, QuantLib::ext::shared_ptr<VolShiftData>>& equityVolShiftData() { return equityVolShiftData_; }
    map<string, string>& commodityCurrencies() { return commodityCurrencies_; }
    map<string, QuantLib::ext::shared_ptr<CommodityCurveShiftData>>& commodityCurveShiftData() { return commodityCurveShiftData_; }
    map<string, QuantLib::ext::shared_ptr<IntradayPowerShiftData>>& intradayPowerCurveShiftData() {
        return intradayPowerCurveShiftData_;
    }
    map<string, QuantLib::ext::shared_ptr<VolShiftData>>& commodityVolShiftData() { return commodityVolShiftData_; }
    map<string, QuantLib::ext::shared_ptr<VolShiftData>>& correlationShiftData() { return correlationShiftData_; }
    map<string, QuantLib::ext::shared_ptr<SpotShiftData>>& securityShiftData() { return securityShiftData_; }
    map<string, QuantLib::ext::shared_ptr<VolShiftData>>& bondFutureVolShiftData() { return bondFutureVolShiftData_; }

    set<ore::analytics::RiskFactorKey::KeyType>& parConversionExcludes() { return parConversionExcludes_; }

    vector<pair<string, string>>& crossGammaFilter() { return crossGammaFilter_; }
    bool& computeGamma() { return computeGamma_; }
    QuantLib::Period& thetaPeriod() { return thetaPeriod_; }
    bool& useSpreadedTermStructures() { return useSpreadedTermStructures_; }

    void setParConversion(const bool b) { parConversion_ = b; }
    void setParConversionMatrixRegularisation(const ore::data::ParConversionMatrixRegularisation& r) { parConversionMatrixRegularisation_ = r; }

    void addDiscountCurveShiftData(const string& s, const QuantLib::ext::shared_ptr<CurveShiftData>& d) {
        discountCurveShiftData_[s] = d;
    }
    void addIndexCurveShiftData(const string& s, const QuantLib::ext::shared_ptr<CurveShiftData>& d) {
        indexCurveShiftData_[s] = d;
    }
    void addYieldCurveShiftData(const string& s, const QuantLib::ext::shared_ptr<CurveShiftData>& d) {
        yieldCurveShiftData_[s] = d;
    }
    void addFxShiftData(const string& s, const QuantLib::ext::shared_ptr<SpotShiftData>& d) { fxShiftData_[s] = d; }
    void addSwaptionVolShiftData(const string& s, const QuantLib::ext::shared_ptr<GenericYieldVolShiftData>& d) { swaptionVolShiftData_[s] = d; }
    void addYieldVolShiftData(const string& s, const QuantLib::ext::shared_ptr<GenericYieldVolShiftData>& d) { yieldVolShiftData_[s] = d; }
    void addCapFloorVolShiftData(const string& s, const QuantLib::ext::shared_ptr<CapFloorVolShiftData>& d) {
        capFloorVolShiftData_[s] = d;
    }
    void addFxVolShiftData(const string& s, const QuantLib::ext::shared_ptr<VolShiftData>& d) { fxVolShiftData_[s] = d; }
    void addCdsVolShiftData(const string& s, const QuantLib::ext::shared_ptr<CdsVolShiftData>& d) { cdsVolShiftData_[s] = d; }
    void addBaseCorrelationShiftData(const string& s, const QuantLib::ext::shared_ptr<BaseCorrelationShiftData>& d) {
        baseCorrelationShiftData_[s] = d;
    }
    void addZeroInflationCurveShiftData(const string& s, const QuantLib::ext::shared_ptr<CurveShiftData>& d) {
        zeroInflationCurveShiftData_[s] = d;
    }
    void addCreditCcys(const string& s, const string& d) { creditCcys_[s] = d; }
    void addCreditCurveShiftData(const string& s, const QuantLib::ext::shared_ptr<CurveShiftData>& d) {
        creditCurveShiftData_[s] = d;
    }
    void addYoyInflationCurveShiftData(const string& s, const QuantLib::ext::shared_ptr<CurveShiftData>& d) {
        yoyInflationCurveShiftData_[s] = d;
    }
    void addYoyInflationCapFloorVolShiftData(const string& s,
                                             const QuantLib::ext::shared_ptr<CapFloorVolShiftData>& d) {
        yoyInflationCapFloorVolShiftData_[s] = d;
    }
    void addZeroInflationCapFloorVolShiftData(const string& s,
                                              const QuantLib::ext::shared_ptr<CapFloorVolShiftData>& d) {
        zeroInflationCapFloorVolShiftData_[s] = d;
    }
    void addEquityShiftData(const string& s, const QuantLib::ext::shared_ptr<SpotShiftData>& d) { equityShiftData_[s] = d; }
    void addDividendYieldShiftData(const string& s, const QuantLib::ext::shared_ptr<CurveShiftData>& d) {
        dividendYieldShiftData_[s] = d;
    }
    void addEquityVolShiftData(const string& s, const QuantLib::ext::shared_ptr<VolShiftData>& d) { equityVolShiftData_[s] = d; }
    void addCommodityCurrencies(const string& s, const string& d) { commodityCurrencies_[s] = d; }
    void addCommodityCurveShiftData(const string& s, const QuantLib::ext::shared_ptr<CommodityCurveShiftData>& d) {
        commodityCurveShiftData_[s] = d;
    }
    void addIntradayPowerCurveShiftData(const string& s, const QuantLib::ext::shared_ptr<IntradayPowerShiftData>& d) {
        intradayPowerCurveShiftData_[s] = d;
    }
    void addCommodityVolShiftData(const string& s, const QuantLib::ext::shared_ptr<VolShiftData>& d) { commodityVolShiftData_[s] = d; }
    void addCorrelationShiftData(const string& s, const QuantLib::ext::shared_ptr<VolShiftData>& d) { correlationShiftData_[s] = d; }
    void addSecurityShiftData(const string& s, const QuantLib::ext::shared_ptr<SpotShiftData>& d) { securityShiftData_[s] = d; }
    void addBondFutureVolShiftData(const string& s, const QuantLib::ext::shared_ptr<VolShiftData>& d) {
        bondFutureVolShiftData_[s] = d;
    }

    void setCrossGammaFilter(const vector<pair<string, string>>& d) { crossGammaFilter_ = d; }
    void setComputeGamma(const bool b) { computeGamma_ = b; }
    void setThetaPeriod(const QuantLib::Period& p) { thetaPeriod_ = p; }
    void setUseSpreadedTermStructures(const bool b) { useSpreadedTermStructures_ = b; }
    void setParConversionExcludeFixings(const std::string b) { parConversionExcludeFixings_ = b; }
    void setDirectPar(bool b) { directPar_ = b; }
    //@}

    //! \name Serialisation
    //@{
    virtual void fromXML(XMLNode* node) override;
    virtual XMLNode* toXML(ore::data::XMLDocument& doc) const override;
    //@}

    //! \name Equality Operators
    //@{
    // bool operator==(const SensitivityScenarioData& rhs);
    // bool operator!=(const SensitivityScenarioData& rhs);
    //@}

    //! Utilities
    //@{
    string getIndexCurrency(string indexName);
    //@}

protected:
    void shiftDataFromXML(XMLNode* child, ShiftData& data, bool ignoreShiftScheme = false);
    void curveShiftDataFromXML(XMLNode* child, CurveShiftData& data, const std::string& key);
    void yieldCurveShiftDataFromXML(ore::data::XMLNode* node, const std::string& containerName,
        const std::string& childName, const std::string& keyAttr,
        std::map<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>& shiftDataMap);
    void intradayPowerShiftDataFromXML(XMLNode* child, IntradayPowerShiftData& data);
    void volShiftDataFromXML(XMLNode* child, VolShiftData& data, const bool requireShiftStrikes = true);
    QuantLib::ext::shared_ptr<CurveShiftDirectParData> curveShiftDataFromXML(XMLNode* parentNode,
        XMLNode* parShiftNode, const std::string& name);
    void populateLinkedCurves(XMLNode* child, CurveShiftData& data, const std::string& key);

    //! toXML helper methods
    //@{
    void shiftDataToXML(ore::data::XMLDocument& doc, XMLNode* node, const ShiftData& data,
        bool ignoreShiftScheme = false) const;
    void curveShiftDataToXML(ore::data::XMLDocument& doc, XMLNode* node, const CurveShiftData& data) const;
    void yieldCurveShiftDataToXML(ore::data::XMLDocument& doc, ore::data::XMLNode* root,
        const std::string& containerName, const std::string& childName, const std::string& keyAttr,
        const std::map<std::string, QuantLib::ext::shared_ptr<CurveShiftData>>& shiftDataMap) const;
    void intradayPowerShiftDataToXML(ore::data::XMLDocument& doc, XMLNode* node,
                                     const IntradayPowerShiftData& data) const;
    void volShiftDataToXML(ore::data::XMLDocument& doc, XMLNode* node, const VolShiftData& data) const;
    void curveShiftDataToXML(ore::data::XMLDocument& doc, XMLNode* node, const CurveShiftDirectParData& data) const;
    //@}

    map<string, QuantLib::ext::shared_ptr<CurveShiftData>> discountCurveShiftData_;     // key: ccy
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>> indexCurveShiftData_;        // key: indexName
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>> yieldCurveShiftData_;        // key: yieldCurveName
    map<string, QuantLib::ext::shared_ptr<SpotShiftData>> fxShiftData_;                // key: ccy pair
    map<string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>> capFloorVolShiftData_; // key: ccy
    map<string, QuantLib::ext::shared_ptr<GenericYieldVolShiftData>> swaptionVolShiftData_;                // key: ccy
    map<string, QuantLib::ext::shared_ptr<GenericYieldVolShiftData>> yieldVolShiftData_;                   // key: securityId
    map<string, QuantLib::ext::shared_ptr<VolShiftData>> fxVolShiftData_;                                  // key: ccy pair
    map<string, QuantLib::ext::shared_ptr<CdsVolShiftData>> cdsVolShiftData_;                              // key: ccy pair
    map<string, QuantLib::ext::shared_ptr<BaseCorrelationShiftData>> baseCorrelationShiftData_;
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>> zeroInflationCurveShiftData_; // key: inflation index name
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>> yoyInflationCurveShiftData_;  // key: yoy inflation index name
    map<string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>> yoyInflationCapFloorVolShiftData_; // key: inflation index name
    map<string, QuantLib::ext::shared_ptr<CapFloorVolShiftData>>
        zeroInflationCapFloorVolShiftData_; // key: inflation index name
    map<string, string> creditCcys_;
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>> creditCurveShiftData_;   // key: credit name
    map<string, QuantLib::ext::shared_ptr<SpotShiftData>> equityShiftData_;                            // key: equity name
    map<string, QuantLib::ext::shared_ptr<VolShiftData>> equityVolShiftData_;                          // key: equity name
    map<string, QuantLib::ext::shared_ptr<CurveShiftData>> dividendYieldShiftData_; // key: equity name
    map<string, std::string> commodityCurrencies_;
    map<string, QuantLib::ext::shared_ptr<CommodityCurveShiftData>> commodityCurveShiftData_;
    map<string, QuantLib::ext::shared_ptr<IntradayPowerShiftData>> intradayPowerCurveShiftData_;
    map<string, QuantLib::ext::shared_ptr<VolShiftData>> correlationShiftData_;
    map<string, QuantLib::ext::shared_ptr<VolShiftData>> commodityVolShiftData_;
    map<string, QuantLib::ext::shared_ptr<SpotShiftData>> securityShiftData_; // key: security name
    map<string, QuantLib::ext::shared_ptr<VolShiftData>> bondFutureVolShiftData_;

    vector<pair<string, string>> crossGammaFilter_;
    bool computeGamma_;
    Period thetaPeriod_;
    bool useSpreadedTermStructures_;
    bool parConversion_;
    set<ore::analytics::RiskFactorKey::KeyType> parConversionExcludes_;
    std::string parConversionExcludeFixings_;
    ore::data::ParConversionMatrixRegularisation parConversionMatrixRegularisation_;

    /* If we have any direct par configurations, switch this to `true`. It is difficult to control this because we 
       have exposed all of the internal maps by reference, so we cannot detect if a user has added a direct par
       configuration. A similar comment applies to `parConversion_`. We rely on the user knowing what they are doing.
     */
    bool directPar_ = false;

private:
    void parDataFromXML(XMLNode* child, CurveShiftParData& data);

    //! toXML helper method
    XMLNode* parDataToXML(ore::data::XMLDocument& doc, const QuantLib::ext::shared_ptr<CurveShiftData>& csd) const;

    // A map from a linked curve to its parent curve e.g. { "IndexCurve", "USD-SOFR" } -> { "DiscountCurve", "USD" }
    std::map<CurveShiftData::CurveId, CurveShiftData::CurveId> linkedCurveToParentCurve_;
};

// Utility to extract the set of keys that are used in a sensi config to qualiffy shift specs
std::set<std::string> getShiftSpecKeys(const SensitivityScenarioData& d);

} // namespace analytics
} // namespace ore
