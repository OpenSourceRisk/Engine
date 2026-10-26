/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
 All rights reserved.
*/

#pragma once

#include <ored/utilities/basicparsers.hpp>

#include <qle/indexes/bondindex.hpp>
#include <qle/instruments/cdsoption.hpp>

#include <ql/cashflows/cpicoupon.hpp>
#include <ql/exercise.hpp>
#include <ql/instruments/averagetype.hpp>
#include <ql/instruments/barriertype.hpp>
#include <ql/instruments/bond.hpp>
#include <ql/instruments/capfloor.hpp>
#include <ql/instruments/doublebarriertype.hpp>
#include <ql/instruments/inflationcapfloor.hpp>
#include <ql/instruments/swaption.hpp>
#include <ql/option.hpp>
#include <ql/position.hpp>
#include <ql/quotes/deltavolquote.hpp>
#include <ql/math/rounding.hpp>

namespace ore {
namespace data {

QuantLib::Position::Type parsePositionType(const string& s);
QuantLib::Protection::Side parseProtectionSide(const string& s);
std::ostream& operator<<(std::ostream& os, const QuantLib::Protection::Side side);
QuantLib::Settlement::Type parseSettlementType(const string& s);
QuantLib::Settlement::Method parseSettlementMethod(const string& s);
QuantLib::Exercise::Type parseExerciseType(const std::string& s);
QuantLib::Option::Type parseOptionType(const std::string& s);
QuantLib::Bond::Price::Type parseBondPriceType(const std::string& s);
std::ostream& operator<<(std::ostream& os, QuantLib::Exercise::Type type);
QuantLib::Barrier::Type parseBarrierType(const string& s);
QuantLib::DoubleBarrier::Type parseDoubleBarrierType(const string& s);
QuantExt::CdsOption::StrikeType parseCdsOptionStrikeType(const std::string& s);
QuantLib::Average::Type parseAverageType(const std::string& s);
QuantExt::BondIndex::PriceQuoteMethod parsePriceQuoteMethod(const std::string& s);
std::ostream& operator<<(std::ostream& os, QuantExt::BondIndex::PriceQuoteMethod);
QuantLib::VolatilityType parseVolatilityQuoteType(const std::string& s);
QuantLib::CapFloor::Type parseCapFloorType(const std::string& s);
QuantLib::YoYInflationCapFloor::Type parseYoYInflationCapFloorType(const std::string& s);

} // namespace data
} // namespace ore
