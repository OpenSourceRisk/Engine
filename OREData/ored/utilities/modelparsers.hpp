/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
 All rights reserved.
*/

#pragma once

#include <ored/utilities/basicparsers.hpp>

#include <qle/methods/multipathgeneratorbase.hpp>
#include <qle/models/crossassetmodel.hpp>
#include <qle/pricingengines/mcengineregression.hpp>
#include <qle/termstructures/sabrparametricvolatility.hpp>
#include <qle/termstructures/sviparametricvolatility.hpp>

#include <ql/any.hpp>
#include <ql/exercise.hpp>
#include <ql/math/matrixutilities/pseudosqrt.hpp>
#include <ql/methods/finitedifferences/solvers/fdmbackwardsolver.hpp>
#include <ql/methods/montecarlo/lsmbasissystem.hpp>
#include <ql/processes/hestonprocess.hpp>
#include <ql/quotes/deltavolquote.hpp>
#include <ql/shared_ptr.hpp>

namespace QuantLib {
class Integrator;
} // namespace QuantLib

namespace ore {
namespace data {

QuantLib::LsmBasisSystem::PolynomialType parsePolynomType(const std::string& s);
std::ostream& operator<<(std::ostream& os, QuantLib::LsmBasisSystem::PolynomialType a);
QuantLib::SobolBrownianGenerator::Ordering parseSobolBrownianGeneratorOrdering(const std::string& s);
QuantLib::SobolRsg::DirectionIntegers parseSobolRsgDirectionIntegers(const std::string& s);
std::ostream& operator<<(std::ostream& os, QuantLib::SobolBrownianGenerator::Ordering t);
std::ostream& operator<<(std::ostream& os, QuantLib::SobolRsg::DirectionIntegers t);
QuantExt::SequenceType parseSequenceType(const std::string& s);
QuantLib::FdmSchemeDesc parseFdmSchemeDesc(const std::string& s);
QuantLib::DeltaVolQuote::AtmType parseAtmType(const std::string& s);
QuantLib::DeltaVolQuote::DeltaType parseDeltaType(const std::string& s);
QuantExt::CrossAssetModel::AssetType parseCamAssetType(const std::string& s);
std::pair<string, string> parseBoostAny(const QuantLib::ext::any& anyType, QuantLib::Size precision = 8);
QuantExt::McRegressionModel::RegressorModel parseRegressorModel(const std::string& s);
QuantExt::McRegressionModel::VarGroupMode parseVarGroupMode(const std::string& s);
QuantExt::McRegressionModel::MarketPriceOfRiskMode parseMarketPriceOfRiskMode(const std::string& s);
QuantExt::SabrParametricVolatility::ModelVariant parseSabrParametricVolatilityModelVariant(const std::string& s);
std::ostream& operator<<(std::ostream& out, QuantExt::SabrParametricVolatility::ModelVariant m);
QuantExt::SviParametricVolatility::ModelVariant parseSviParametricVolatilityModelVariant(const std::string& s);
std::ostream& operator<<(std::ostream& out, QuantExt::SviParametricVolatility::ModelVariant m);
QuantLib::SalvagingAlgorithm::Type parseSalvagingAlgorithmType(const std::string& s);
std::ostream& operator<<(std::ostream& os, QuantLib::SalvagingAlgorithm::Type type);
QuantLib::HestonProcess::Discretization parseHestonProcessDiscretization(const std::string& s);
std::ostream& operator<<(std::ostream& os, QuantLib::HestonProcess::Discretization dis);
QuantLib::ext::shared_ptr<QuantLib::Integrator> parseIntegrationPolicy(const std::string& s);
QuantLib::Rounding::Type parseRoundingType(const std::string& s);

enum class AssetClass { EQ, FX, COM, IR, INF, CR, BOND, BOND_INDEX, PORTFOLIO_DETAILS };
AssetClass parseAssetClass(const std::string& s);
std::ostream& operator<<(std::ostream& os, AssetClass a);

enum class Extrapolation { None, UseInterpolator, Flat };
Extrapolation parseExtrapolation(const std::string& s);
std::ostream& operator<<(std::ostream& os, Extrapolation extrap);

enum class ParConversionMatrixRegularisation { Silent, Warning, Disable };
ParConversionMatrixRegularisation parseParConversionMatrixRegularisation(const std::string& s);
std::ostream& operator<<(std::ostream& os, ParConversionMatrixRegularisation regularisation);

} // namespace data
} // namespace ore
