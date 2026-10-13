/*
 Copyright (C) 2016-2021 Quaternion Risk Management Ltd
 Copyright (C) 2021 Skandinaviska Enskilda Banken AB (publ)
 All rights reserved.

 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License. You should have received a
 copy of the license along with this program.
 The license is also available online at <http://opensourcerisk.org>

 This program is distributed on the basis that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the license for more details.
*/

#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/to_string.hpp>
#include <ored/configuration/conventions.hpp>

#include <ored/scripting/models/heston.hpp>

#include <qle/instruments/cashflowresults.hpp>
#include <qle/instruments/pathlevelresult.hpp>
#include <qle/models/assetmodelwrapper.hpp>

#include <ql/errors.hpp>
#include <ql/math/integrals/kronrodintegral.hpp>
#include <ql/math/integrals/segmentintegral.hpp>
#include <ql/math/integrals/simpsonintegral.hpp>

#include <boost/algorithm/string.hpp>

#include <iomanip>
#include <map>
#include <regex>
#include <sstream>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

namespace ore {
namespace data {

QuantLib::LsmBasisSystem::PolynomialType parsePolynomType(const std::string& s) {
    static map<string, LsmBasisSystem::PolynomialType> poly = {
        {"Monomial", LsmBasisSystem::PolynomialType::Monomial},
        {"Laguerre", LsmBasisSystem::PolynomialType::Laguerre},
        {"Hermite", LsmBasisSystem::PolynomialType::Hermite},
        {"Hyperbolic", LsmBasisSystem::PolynomialType::Hyperbolic},
        {"Legendre", LsmBasisSystem::PolynomialType::Legendre},
        {"Chebyshev", LsmBasisSystem::PolynomialType::Chebyshev},
        {"Chebyshev2nd", LsmBasisSystem::PolynomialType::Chebyshev2nd},
    };

    auto it = poly.find(s);
    if (it != poly.end()) {
        return it->second;
    } else {
        QL_FAIL("Polynom type \"" << s << "\" not recognized");
    }
}

std::ostream& operator<<(std::ostream& os, QuantLib::LsmBasisSystem::PolynomialType a) {
    switch (a) {
    case LsmBasisSystem::PolynomialType::Monomial:
        return os << "Monomial";
    case LsmBasisSystem::PolynomialType::Laguerre:
        return os << "Laguerre";
    case LsmBasisSystem::PolynomialType::Hermite:
        return os << "Hermite";
    case LsmBasisSystem::PolynomialType::Hyperbolic:
        return os << "Hyperbolic";
    case LsmBasisSystem::PolynomialType::Legendre:
        return os << "Legendre";
    case LsmBasisSystem::PolynomialType::Chebyshev:
        return os << "Chebychev";
    case LsmBasisSystem::PolynomialType::Chebyshev2nd:
        return os << "Chebychev2nd";
    default:
        QL_FAIL("unknown LsmBasisSystem::PolynomialType '" << static_cast<int>(a) << "'");
    }
}

SobolBrownianGenerator::Ordering parseSobolBrownianGeneratorOrdering(const std::string& s) {
    static map<string, SobolBrownianGenerator::Ordering> m = {{"Factors", SobolBrownianGenerator::Ordering::Factors},
                                                              {"Steps", SobolBrownianGenerator::Ordering::Steps},
                                                              {"Diagonal", SobolBrownianGenerator::Ordering::Diagonal}};
    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("SobolBrownianGenerator ordering \"" << s << "\" not recognized");
    }
}

SobolRsg::DirectionIntegers parseSobolRsgDirectionIntegers(const std::string& s) {
    static map<string, SobolRsg::DirectionIntegers> m = {
        {"Unit", SobolRsg::DirectionIntegers::Unit},
        {"Jaeckel", SobolRsg::DirectionIntegers::Jaeckel},
        {"SobolLevitan", SobolRsg::DirectionIntegers::SobolLevitan},
        {"SobolLevitanLemieux", SobolRsg::DirectionIntegers::SobolLevitanLemieux},
        {"JoeKuoD5", SobolRsg::DirectionIntegers::JoeKuoD5},
        {"JoeKuoD6", SobolRsg::DirectionIntegers::JoeKuoD6},
        {"JoeKuoD7", SobolRsg::DirectionIntegers::JoeKuoD7},
        {"Kuo", SobolRsg::DirectionIntegers::Kuo},
        {"Kuo2", SobolRsg::DirectionIntegers::Kuo2},
        {"Kuo3", SobolRsg::DirectionIntegers::Kuo3}};
    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("SobolRsg direction integers \"" << s << "\" not recognized");
    }
}


SequenceType parseSequenceType(const std::string& s) {
    static map<string, SequenceType> seq = {
        {"MersenneTwister", SequenceType::MersenneTwister},
        {"MersenneTwisterAntithetic", SequenceType::MersenneTwisterAntithetic},
        {"Sobol", SequenceType::Sobol},
        {"SobolBrownianBridge", SequenceType::SobolBrownianBridge},
        {"Burley2020SobolBrownianBridge", SequenceType::Burley2020SobolBrownianBridge}};
    auto it = seq.find(s);
    if (it != seq.end())
        return it->second;
    else
        QL_FAIL("sequence type \"" << s << "\" not recognised");
}


FdmSchemeDesc parseFdmSchemeDesc(const std::string& s) {
    static std::map<std::string, FdmSchemeDesc> m = {{"CrankNicolson", FdmSchemeDesc::CrankNicolson()},
                                                     {"Hundsdorfer", FdmSchemeDesc::Hundsdorfer()},
                                                     {"Douglas", FdmSchemeDesc::Douglas()},
                                                     {"CraigSneyd", FdmSchemeDesc::CraigSneyd()},
                                                     {"ModifiedCraigSneyd", FdmSchemeDesc::ModifiedCraigSneyd()},
                                                     {"ImplicitEuler", FdmSchemeDesc::ImplicitEuler()},
                                                     {"ExplicitEuler", FdmSchemeDesc::ExplicitEuler()},
                                                     {"MethodOfLines", FdmSchemeDesc::MethodOfLines()},
                                                     {"TrBDF2", FdmSchemeDesc::TrBDF2()}};

    auto it = m.find(s);
    if (it != m.end())
        return it->second;
    else
        QL_FAIL("fdm scheme \"" << s << "\" not recognised");
}

AssetClass parseAssetClass(const std::string& s) {
    static map<string, AssetClass> assetClasses = {{"EQ", AssetClass::EQ},     {"FX", AssetClass::FX},
                                                   {"COM", AssetClass::COM},   {"IR", AssetClass::IR},
                                                   {"INF", AssetClass::INF},   {"CR", AssetClass::CR},
                                                   {"BOND", AssetClass::BOND}, {"BOND_INDEX", AssetClass::BOND_INDEX}, {"PORTFOLIO_DETAILS", AssetClass::PORTFOLIO_DETAILS}};
    auto it = assetClasses.find(s);
    if (it != assetClasses.end()) {
        return it->second;
    } else {
        QL_FAIL("AssetClass \"" << s << "\" not recognized");
    }
}

std::ostream& operator<<(std::ostream& os, AssetClass a) {
    switch (a) {
    case AssetClass::EQ:
        return os << "EQ";
    case AssetClass::FX:
        return os << "FX";
    case AssetClass::COM:
        return os << "COM";
    case AssetClass::IR:
        return os << "IR";
    case AssetClass::INF:
        return os << "INF";
    case AssetClass::CR:
        return os << "CR";
    case AssetClass::BOND:
        return os << "BOND";
    case AssetClass::BOND_INDEX:
        return os << "BOND_INDEX";
    case AssetClass::PORTFOLIO_DETAILS:
        return os << "PORTFOLIO_DETAILS";
    default:
        QL_FAIL("Unknown AssetClass");
    }
}

DeltaVolQuote::AtmType parseAtmType(const std::string& s) {
    static map<string, DeltaVolQuote::AtmType> m = {{"AtmNull", DeltaVolQuote::AtmNull},
                                                    {"AtmSpot", DeltaVolQuote::AtmSpot},
                                                    {"AtmFwd", DeltaVolQuote::AtmFwd},
                                                    {"AtmDeltaNeutral", DeltaVolQuote::AtmDeltaNeutral},
                                                    {"AtmVegaMax", DeltaVolQuote::AtmVegaMax},
                                                    {"AtmGammaMax", DeltaVolQuote::AtmGammaMax},
                                                    {"AtmPutCall50", DeltaVolQuote::AtmPutCall50}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("ATM type \"" << s << "\" not recognized");
    }
}

DeltaVolQuote::DeltaType parseDeltaType(const std::string& s) {
    static map<string, DeltaVolQuote::DeltaType> m = {{"Spot", DeltaVolQuote::Spot},
                                                      {"Fwd", DeltaVolQuote::Fwd},
                                                      {"PaSpot", DeltaVolQuote::PaSpot},
                                                      {"PaFwd", DeltaVolQuote::PaFwd}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Delta type \"" << s << "\" not recognized");
    }
}

//! Parse Extrapolation from string
Extrapolation parseExtrapolation(const string& s) {
    if (s == "None") {
        return Extrapolation::None;
    } else if (s == "UseInterpolator" || s == "Linear") {
        return Extrapolation::UseInterpolator;
    } else if (s == "Flat") {
        return Extrapolation::Flat;
    } else {
        QL_FAIL("Extrapolation '" << s << "' not recognized");
    }
}

//! Write Extrapolation, \p extrap, to stream.
std::ostream& operator<<(std::ostream& os, Extrapolation extrap) {
    switch (extrap) {
    case Extrapolation::None:
        return os << "None";
    case Extrapolation::UseInterpolator:
        return os << "UseInterpolator";
    case Extrapolation::Flat:
        return os << "Flat";
    default:
        QL_FAIL("Unknown Extrapolation");
    }
}


QuantExt::CrossAssetModel::AssetType parseCamAssetType(const string& s) {
    if (s == "IR") {
        return QuantExt::CrossAssetModel::AssetType::IR;
    } else if (s == "FX") {
        return QuantExt::CrossAssetModel::AssetType::FX;
    } else if (s == "INF") {
        return QuantExt::CrossAssetModel::AssetType::INF;
    } else if (s == "CR") {
        return QuantExt::CrossAssetModel::AssetType::CR;
    } else if (s == "EQ") {
        return QuantExt::CrossAssetModel::AssetType::EQ;
    } else if (s == "COM") {
        return QuantExt::CrossAssetModel::AssetType::COM;
    } else if (s == "CrState") {
        return QuantExt::CrossAssetModel::AssetType::CrState;
    } else {
        QL_FAIL("Unknown cross asset model type " << s);
    }
}

pair<string, string> parseBoostAny(const QuantLib::ext::any& anyType, Size precision) {
    string resultType;
    std::ostringstream oss;

    if (anyType.type() == typeid(int)) {
        resultType = "int";
        int r = QuantLib::ext::any_cast<int>(anyType);
        oss << std::fixed << std::setprecision(precision) << r;
    } else if (anyType.type() == typeid(Size)) {
        resultType = "size";
        int r = QuantLib::ext::any_cast<Size>(anyType);
        oss << std::fixed << std::setprecision(precision) << r;
    } else if (anyType.type() == typeid(double)) {
        resultType = "double";
        double r = QuantLib::ext::any_cast<double>(anyType);
        if (r != Null<Real>())
            oss << std::fixed << std::setprecision(precision) << r;
    } else if (anyType.type() == typeid(std::string)) {
        resultType = "string";
        auto const& r = QuantLib::ext::any_cast<const std::string&>(anyType);
        oss << std::fixed << std::setprecision(precision) << r;
    } else if (anyType.type() == typeid(Date)) {
        resultType = "date";
        oss << io::iso_date(QuantLib::ext::any_cast<Date>(anyType));
    } else if (anyType.type() == typeid(bool)) {
        resultType = "bool";
        oss << std::boolalpha << QuantLib::ext::any_cast<bool>(anyType);
    } else if (anyType.type() == typeid(std::vector<bool>)) {
        resultType = "vector_bool";
        auto const& r = QuantLib::ext::any_cast<const std::vector<bool>&>(anyType);
        if (r.size() == 0) {
            oss << "";
        } else {
            oss << std::boolalpha << "\"" << QuantLib::ext::any_cast<bool>(anyType);
            for (Size i = 1; i < r.size(); i++) {
                oss << ", " << r[i];
            }
            oss << "\"";
        }
    } else if (anyType.type() == typeid(std::vector<double>)) {
        resultType = "vector_double";
        auto const& r = QuantLib::ext::any_cast<const std::vector<double>&>(anyType);
        if (r.size() == 0) {
            oss << "";
        } else {
            oss << std::fixed << std::setprecision(precision) << "\"";
            if (r[0] != Null<Real>())
                oss << r[0];
            for (Size i = 1; i < r.size(); i++) {
                oss << ", ";
                if (r[i] != Null<Real>())
                    oss << r[i];
            }
            oss << "\"";
        }
    } else if (anyType.type() == typeid(std::vector<Date>)) {
        resultType = "vector_date";
        auto const& r = QuantLib::ext::any_cast<const std::vector<Date>&>(anyType);
        if (r.size() == 0) {
            oss << "";
        } else {
            oss << std::fixed << std::setprecision(precision) << "\"" << to_string(r[0]);
            for (Size i = 1; i < r.size(); i++) {
                oss << ", " << to_string(r[i]);
            }
            oss << "\"";
        }
    } else if (anyType.type() == typeid(std::vector<std::string>)) {
        resultType = "vector_string";
        auto const& r = QuantLib::ext::any_cast<const std::vector<std::string>&>(anyType);
        if (r.size() == 0) {
            oss << "";
        } else {
            oss << std::fixed << std::setprecision(precision) << "\"" << r[0];
            for (Size i = 1; i < r.size(); i++) {
                oss << ", " << r[i];
            }
            oss << "\"";
        }
    } else if (anyType.type() == typeid(std::vector<CashFlowResults>)) {
        resultType = "vector_cashflows";
        auto const& r = QuantLib::ext::any_cast<const std::vector<CashFlowResults>&>(anyType);
        if (!r.empty()) {
            oss << std::fixed << std::setprecision(precision) << "\"" << r[0];
            for (Size i = 1; i < r.size(); ++i) {
                oss << ", " << r[i];
            }
            oss << "\"";
        }
    } else if (anyType.type() == typeid(QuantLib::Matrix)) {
        resultType = "matrix";
        auto const& r = QuantLib::ext::any_cast<const QuantLib::Matrix&>(anyType);
        std::regex pattern("\n");
        std::ostringstream tmp;
        tmp << std::setprecision(precision) << r;
        oss << std::fixed << std::regex_replace(tmp.str(), pattern, std::string(""));
    } else if (anyType.type() == typeid(QuantLib::Array)) {
        resultType = "array";
        auto const& r = QuantLib::ext::any_cast<const QuantLib::Array&>(anyType);
        oss << std::fixed << std::setprecision(precision) << r;
    } else if (anyType.type() == typeid(QuantLib::Currency)) {
        resultType = "currency";
        auto const& r = QuantLib::ext::any_cast<const QuantLib::Currency&>(anyType);
        oss << r;
    } else if (anyType.type() == typeid(std::vector<PathLevelResult>)) {
        resultType = "path_level_results";
        oss << "see separate report";
    } else if (anyType.type() == typeid(std::vector<AssetModelCalibrationResults>)) {
        resultType = "vector_calibration_results";
        oss << "see separate reports";
    } else {
      ALOG("Unsupported QuantLib::ext::any type");
        resultType = "unsupported_type";
    }
    return make_pair(resultType, oss.str());
}


QuantLib::Rounding::Type parseRoundingType(const std::string& s) {
    static map<string, QuantLib::Rounding::Type> m = {{"Up", QuantLib::Rounding::Type::Up},
                                                      {"Down", QuantLib::Rounding::Type::Down},
                                                      {"Closest", QuantLib::Rounding::Type::Closest},
                                                      {"Floor", QuantLib::Rounding::Type::Floor},
                                                      {"Ceiling", QuantLib::Rounding::Type::Ceiling}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Rounding type \"" << s << "\" not recognized");
    }
}


std::ostream& operator<<(std::ostream& os, SobolBrownianGenerator::Ordering t) {
    static map<SobolBrownianGenerator::Ordering, string> m = {{SobolBrownianGenerator::Ordering::Factors, "Factors"},
                                                              {SobolBrownianGenerator::Ordering::Steps, "Steps"},
                                                              {SobolBrownianGenerator::Ordering::Diagonal, "Diagonal"}};
    auto it = m.find(t);
    if (it != m.end()) {
        return os << it->second;
    } else {
        QL_FAIL("Internal error: unknown SobolBrownianGenerator::Ordering - check implementation of operator<< "
                "for this enum");
    }
}

std::ostream& operator<<(std::ostream& os, SobolRsg::DirectionIntegers t) {
    static map<SobolRsg::DirectionIntegers, string> m = {
        {SobolRsg::DirectionIntegers::Unit, "Unit"},
        {SobolRsg::DirectionIntegers::Jaeckel, "Jaeckel"},
        {SobolRsg::DirectionIntegers::SobolLevitan, "SobolLevitan"},
        {SobolRsg::DirectionIntegers::SobolLevitanLemieux, "SobolLevitanLemieux"},
        {SobolRsg::DirectionIntegers::JoeKuoD5, "JoeKuoD5"},
        {SobolRsg::DirectionIntegers::JoeKuoD6, "JoeKuoD6"},
        {SobolRsg::DirectionIntegers::JoeKuoD7, "JoeKuoD7"},
        {SobolRsg::DirectionIntegers::Kuo, "Kuo"},
        {SobolRsg::DirectionIntegers::Kuo2, "Kuo2"},
        {SobolRsg::DirectionIntegers::Kuo3, "Kuo3"}};
    auto it = m.find(t);
    if (it != m.end()) {
        return os << it->second;
    } else {
        QL_FAIL("Internal error: unknown SobolRsg::DirectionIntegers - check implementation of operator<< "
                "for this enum");
    }
}

using ADCP = CommodityFutureConvention::AveragingData::CalculationPeriod;

ostream& operator<<(ostream& os, Rounding::Type t) {
    static map<Rounding::Type, string> m = {{Rounding::Type::Up, "Up"},
                                            {Rounding::Type::Down, "Down"},
                                            {Rounding::Type::Closest, "Closest"},
                                            {Rounding::Type::Floor, "Floor"},
                                            {Rounding::Type::Ceiling, "Ceiling"}};
    auto it = m.find(t);
    if (it != m.end()) {
        return os << it->second;
    } else {
        QL_FAIL("Internal error: unknown Rounding::Type - check implementation of operator<< "
                "for this enum");
    }
}

using QuantExt::CdsOption;

QuantExt::McRegressionModel::RegressorModel parseRegressorModel(const std::string& s) {
    if (s == "Simple")
        return McRegressionModel::RegressorModel::Simple;
    else if (s == "Lagged")
        return McRegressionModel::RegressorModel::Lagged;
    else if (s == "LaggedIR")
        return McRegressionModel::RegressorModel::LaggedIR;
    else if (s == "LaggedFX")
        return McRegressionModel::RegressorModel::LaggedFX;
    else if (s == "LaggedEQ")
        return McRegressionModel::RegressorModel::LaggedEQ;
    else {
        QL_FAIL("RegressorModel '" << s << "' not recognized, expected Simple, Lagged, LaggedIR, LaggedFX, LaggedEQ");
    }
}

QuantExt::McRegressionModel::VarGroupMode parseVarGroupMode(const std::string& s) {
    if (s == "Global")
        return McRegressionModel::VarGroupMode::Global;
    else if (s == "Trivial")
        return McRegressionModel::VarGroupMode::Trivial;
    else {
        QL_FAIL("VarGroupMode '" << s << "' not recognized, expected Global, Trivial");
    }
}

QuantExt::McRegressionModel::MarketPriceOfRiskMode parseMarketPriceOfRiskMode(const std::string& s) {
    if (s == "NumeraireChange")
        return McRegressionModel::MarketPriceOfRiskMode::NumeraireChange;
    else if (s == "WeightedRegression")
        return McRegressionModel::MarketPriceOfRiskMode::WeightedRegression;
    else if (s == "Unadjusted")
        return McRegressionModel::MarketPriceOfRiskMode::Unadjusted;
    else {
        QL_FAIL("MarketPriceOfRiskMode '" << s
                                          << "' not recognized, expected NumeraireChange, WeightedRegression, "
                                             "Unadjusted");
    }
}


SabrParametricVolatility::ModelVariant parseSabrParametricVolatilityModelVariant(const std::string& s) {
    static map<string, SabrParametricVolatility::ModelVariant> m = {
        {"Hagan2002Lognormal", SabrParametricVolatility::ModelVariant::Hagan2002Lognormal},
        {"Hagan2002Normal", SabrParametricVolatility::ModelVariant::Hagan2002Normal},
        {"Hagan2002NormalZeroBeta", SabrParametricVolatility::ModelVariant::Hagan2002NormalZeroBeta},
        {"Antonov2015FreeBoundaryNormal", SabrParametricVolatility::ModelVariant::Antonov2015FreeBoundaryNormal},
        {"KienitzLawsonSwaynePde", SabrParametricVolatility::ModelVariant::KienitzLawsonSwaynePde},
        {"FlochKennedy", SabrParametricVolatility::ModelVariant::FlochKennedy}};
    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL(
            "SabrParametricVolatilityModelVariant '"
            << s
            << "' not recognized, expected one of 'Hagan2002Lognormal', 'Hagan2002Normal', 'Hagan2002NormalZeroBeta', "
               "'Antonov2015FreeBoundaryNormal', 'KienitzLawsonSwaynePde', 'FlochKennedy'.");
    }
}

std::ostream& operator<<(std::ostream& out, SabrParametricVolatility::ModelVariant m) {
    if (m == SabrParametricVolatility::ModelVariant::Hagan2002Lognormal) {
        out << "Hagan2002Lognormal";
    } else if (m == SabrParametricVolatility::ModelVariant::Hagan2002Normal) {
        out << "Hagan2002Normal";
    } else if (m == SabrParametricVolatility::ModelVariant::Hagan2002NormalZeroBeta) {
        out << "Hagan200NormalZeroBeta";
    } else if (m == SabrParametricVolatility::ModelVariant::Antonov2015FreeBoundaryNormal) {
        out << "AntonovNormalZeroBeta";
    } else if (m == SabrParametricVolatility::ModelVariant::KienitzLawsonSwaynePde) {
        out << "KienitzLawsonSwaynePde";
    } else if (m == SabrParametricVolatility::ModelVariant::FlochKennedy) {
        out << "FlochKennedy";
    } else {
        QL_FAIL("SabrParametricVolatility::ModelVariant (" << static_cast<int>(m)
                                                           << ") not recognized. This is an internal error.");
    }
    return out;
}

SviParametricVolatility::ModelVariant parseSviParametricVolatilityModelVariant(const std::string& s) {
    static map<string, SviParametricVolatility::ModelVariant> m = {
        {"Gatheral2004SviRaw", SviParametricVolatility::ModelVariant::Gatheral2004SviRaw},
        {"Gatheral2004SviNatural", SviParametricVolatility::ModelVariant::Gatheral2004SviNatural},
        {"Gatheral2004SviJw", SviParametricVolatility::ModelVariant::Gatheral2004SviJw},
        {"Gatheral2012SsviHeston", SviParametricVolatility::ModelVariant::Gatheral2012SsviHeston},
        {"Gatheral2012SsviPowerLaw", SviParametricVolatility::ModelVariant::Gatheral2012SsviPowerLaw},
        {"HendriksMartini2017EssviFirstPowerLaw", SviParametricVolatility::ModelVariant::HendriksMartini2017EssviFirstPowerLaw},
        {"HendriksMartini2017EssviSecondPowerLaw", SviParametricVolatility::ModelVariant::HendriksMartini2017EssviSecondPowerLaw},
        {"CorbettaEtAl2019Essvi", SviParametricVolatility::ModelVariant::CorbettaEtAl2019Essvi},
        {"Mingone2022EssviGJ", SviParametricVolatility::ModelVariant::Mingone2022EssviGJ},
        {"Mingone2022EssviMM", SviParametricVolatility::ModelVariant::Mingone2022EssviMM}};
    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL(
            "SviParametricVolatilityModelVariant '"
            << s
            << "' not recognized, expected one of 'Gatheral2004SviRaw', 'Gatheral2004SviNatural', 'Gatheral2004SviJw', "
               "'Gatheral2012SsviHeston', 'Gatheral2012SsviPowerLaw', 'HendriksMartini2017EssviFirstPowerLaw', "
               "'HendriksMartini2017EssviSecondPowerLaw', 'CorbettaEtAl2019Essvi', 'Mingone2022EssviGJ', 'Mingone2022EssviMM'.");
    }
}

std::ostream& operator<<(std::ostream& out, SviParametricVolatility::ModelVariant m) {
    if (m == SviParametricVolatility::ModelVariant::Gatheral2004SviRaw) {
        out << "Gatheral2004SviRaw";
    } else if (m == SviParametricVolatility::ModelVariant::Gatheral2004SviNatural) {
        out << "Gatheral2004SviNatural";
    } else if (m == SviParametricVolatility::ModelVariant::Gatheral2004SviJw) {
        out << "Gatheral2004SviJw";
    } else if (m == SviParametricVolatility::ModelVariant::Gatheral2012SsviHeston) {
        out << "Gatheral2012SsviHeston";
    } else if (m == SviParametricVolatility::ModelVariant::Gatheral2012SsviPowerLaw) {
        out << "Gatheral2012SsviPowerLaw";
    } else if (m == SviParametricVolatility::ModelVariant::HendriksMartini2017EssviFirstPowerLaw) {
        out << "HendriksMartini2017EssviFirstPowerLaw";
    } else if (m == SviParametricVolatility::ModelVariant::HendriksMartini2017EssviSecondPowerLaw) {
        out << "HendriksMartini2017EssviSecondPowerLaw";
    } else if (m == SviParametricVolatility::ModelVariant::CorbettaEtAl2019Essvi) {
        out << "CorbettaEtAl2019Essvi";
    } else if (m == SviParametricVolatility::ModelVariant::Mingone2022EssviGJ) {
        out << "Mingone2022EssviGJ";
    } else if (m == SviParametricVolatility::ModelVariant::Mingone2022EssviMM) {
        out << "Mingone2022EssviMM";
    } else {
        QL_FAIL("SviParametricVolatility::ModelVariant (" << static_cast<int>(m)
                                                          << ") not recognized. This is an internal error.");
    }
    return out;
}


SalvagingAlgorithm::Type parseSalvagingAlgorithmType(const std::string& s) {
    static map<string, SalvagingAlgorithm::Type> m = {{"None", SalvagingAlgorithm::None},
                                                      {"Spectral", SalvagingAlgorithm::Spectral},
                                                      {"Hypersphere", SalvagingAlgorithm::Hypersphere},
                                                      {"LowerDiagonal", SalvagingAlgorithm::LowerDiagonal},
                                                      {"Higham", SalvagingAlgorithm::Higham},
                                                      {"Principal", SalvagingAlgorithm::Principal}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("SalvagingAlgorithm type \"" << s << "\" not recognized");
    }
}

std::ostream& operator<<(std::ostream& os, SalvagingAlgorithm::Type type) {

    if (type == SalvagingAlgorithm::None) {
        os << "None";
    } else if (type == SalvagingAlgorithm::Spectral) {
        os << "Spectral";
    } else if (type == SalvagingAlgorithm::Hypersphere) {
        os << "Hypersphere";
    } else if (type == SalvagingAlgorithm::LowerDiagonal) {
        os << "LowerDiagonal";
    } else if (type == SalvagingAlgorithm::Higham) {
        os << "Higham";
    } else if (type == SalvagingAlgorithm::Principal) {
        os << "Principal";
    } else {
        QL_FAIL("SalvagingAlgorithm::Type ("
                << static_cast<int>(type)
                << " not recognized. Expected 'None', 'Spectral', 'Hypersphere', 'LowerDiagonal', 'Higham', 'Principal'.");
    }

    return os;
}


QuantLib::ext::shared_ptr<Integrator> parseIntegrationPolicy(const std::string& s) {
    if (s.empty())
        return nullptr;
    vector<string> tokens;
    boost::split(tokens, s, boost::is_any_of(","));
    QL_REQUIRE(!tokens.empty(), "parseIntegrationPolicy(" << s << "): no tokens found.");
    if (tokens[0] == "Simpson") {
        QL_REQUIRE(tokens.size() == 4, "parseIntegrationPolicy(" << s << "): expected 4 tokens.");
        return QuantLib::ext::make_shared<SimpsonIntegral>(parseReal(tokens[1]), parseInteger(tokens[2]),
                                                           parseInteger(tokens[3]));
    } else if (tokens[0] == "Segment") {
        QL_REQUIRE(tokens.size() == 2, "parseIntegrationPolicy(" << s << "): expected 2 tokens.");
        return QuantLib::ext::make_shared<SegmentIntegral>(parseReal(tokens[1]));
    } else if (tokens[0] == "GaussKronrodNonAdaptive") {
        QL_REQUIRE(tokens.size() == 4, "parseIntegrationPolicy(" << s << "): expected 4 tokens.");
        return QuantLib::ext::make_shared<GaussKronrodNonAdaptive>(parseReal(tokens[1]), parseInteger(tokens[2]),
                                                                   parseReal(tokens[3]));
    } else if (tokens[0] == "GaussKronrodAdaptive") {
        QL_REQUIRE(tokens.size() == 3, "parseIntegrationPolicy(" << s << "): expected 3 tokens.");
        return QuantLib::ext::make_shared<GaussKronrodAdaptive>(parseReal(tokens[1]), parseInteger(tokens[2]));
    } else {
        QL_FAIL("parseIntegrationPolicy(" << s << "): not recognized");
    }
}


ParConversionMatrixRegularisation parseParConversionMatrixRegularisation(const std::string& s) {
    if (s == "Silent") {
        return ParConversionMatrixRegularisation::Silent;
    } else if (s == "Warning") {
        return ParConversionMatrixRegularisation::Warning;
    } else if (s == "Disable") {
        return ParConversionMatrixRegularisation::Disable;
    } else {
        QL_FAIL("Invalid ParConversionMatrixRegularisation: " << s << ". Valid values are: Silent, Warning, Disable");
    }
}

std::ostream& operator<<(std::ostream& os, ParConversionMatrixRegularisation regularisation) {
    if (regularisation == ParConversionMatrixRegularisation::Silent) {
        os << "Silent";
    } else if (regularisation == ParConversionMatrixRegularisation::Warning) {
        os << "Warning";
    } else if (regularisation == ParConversionMatrixRegularisation::Disable) {
        os << "Disable";
    } else {
        QL_FAIL("Unknown ParConversionMatrixRegularisation");
    }
    return os;
}

HestonProcess::Discretization parseHestonProcessDiscretization(const std::string& s) {
    static std::map<std::string, HestonProcess::Discretization> m = {
        {"PartialTruncation", HestonProcess::PartialTruncation},
        {"FullTruncation", HestonProcess::FullTruncation},
        {"Reflection", HestonProcess::Reflection},
        {"NonCentralChiSquareVariance", HestonProcess::NonCentralChiSquareVariance},
        {"QuadraticExponential", HestonProcess::QuadraticExponential},
        {"QuadraticExponentialMartingale", HestonProcess::QuadraticExponentialMartingale},
        {"BroadieKayaExactSchemeLobatto", HestonProcess::BroadieKayaExactSchemeLobatto},
        {"BroadieKayaExactSchemeLaguerre", HestonProcess::BroadieKayaExactSchemeLaguerre},
        {"BroadieKayaExactSchemeTrapezoidal", HestonProcess::BroadieKayaExactSchemeTrapezoidal}};
    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Cannot convert \"" << s << "\" to HestonProcess::Discretization");
    }
}

std::ostream& operator<<(std::ostream& os, HestonProcess::Discretization dis) {
    if (dis == HestonProcess::PartialTruncation) {
        os << "PartialTruncation";
    } else if (dis == HestonProcess::FullTruncation) {
        os << "FullTruncation";
    } else if (dis == HestonProcess::Reflection) {
        os << "Reflection";
    } else if (dis == HestonProcess::NonCentralChiSquareVariance) {
        os << "NonCentralChiSquareVariance";
    } else if (dis == HestonProcess::QuadraticExponential) {
        os << "QuadraticExponential";
    } else if (dis == HestonProcess::QuadraticExponentialMartingale) {
        os << "QuadraticExponentialMartingale";
    } else if (dis == HestonProcess::BroadieKayaExactSchemeLobatto) {
        os << "BroadieKayaExactSchemeLobatto";
    } else if (dis == HestonProcess::BroadieKayaExactSchemeLaguerre) {
        os << "BroadieKayaExactSchemeLaguerre";
    } else if (dis == HestonProcess::BroadieKayaExactSchemeTrapezoidal) {
        os << "BroadieKayaExactSchemeTrapezoidal";
    } else {
        QL_FAIL("Unknown HestonProcess::Discretization");
    }
    return os;
}


} // namespace data
} // namespace ore
