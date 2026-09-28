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

#include <ored/utilities/instrumentparsers.hpp>

#include <ql/errors.hpp>

#include <map>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

namespace ore {
namespace data {

QuantLib::Bond::Price::Type parseBondPriceType(const string& s) {
    static map<string, QuantLib::Bond::Price::Type> m = {{"Clean", QuantLib::Bond::Price::Type::Clean},
                                                         {"Dirty", QuantLib::Bond::Price::Type::Dirty}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("BondPriceType \"" << s << "\" not recognized");
    }
}

Position::Type parsePositionType(const std::string& s) {
    static map<string, Position::Type> m = {
        {"Long", Position::Long},
        {"Short", Position::Short},
        {"L", Position::Long},
        {"S", Position::Short},
    };

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Position type \"" << s << "\" not recognized");
    }
}

Protection::Side parseProtectionSide(const std::string& s) {
    static map<string, Protection::Side> m = {
        {"Buyer", Protection::Buyer},
        {"Seller", Protection::Seller},
        {"B", Protection::Buyer},
        {"S", Protection::Seller},
        {"Payer", Protection::Buyer},
        {"Receiver", Protection::Seller},
        {"P", Protection::Buyer},
        {"R", Protection::Seller}
    };

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Protection side \"" << s << "\" not recognized");
    }
}

ostream& operator<<(ostream& os, const Protection::Side side)
{
    switch (side) {
        case Protection::Buyer:
            return os << "Buyer";
        case Protection::Seller:
            return os << "Seller";
        default:
            QL_FAIL("Unknown Protection::Side");
    }
}

Settlement::Type parseSettlementType(const std::string& s) {
    static map<string, Settlement::Type> m = {
        {"Cash", Settlement::Cash},
        {"Physical", Settlement::Physical},
        {"C", Settlement::Cash},
        {"P", Settlement::Physical},
    };

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Settlement type \"" << s << "\" not recognized");
    }
}

Settlement::Method parseSettlementMethod(const std::string& s) {
    static map<string, Settlement::Method> m = {
        {"PhysicalOTC", Settlement::PhysicalOTC},
        {"PhysicalCleared", Settlement::PhysicalCleared},
        {"CollateralizedCashPrice", Settlement::CollateralizedCashPrice},
        {"ParYieldCurve", Settlement::ParYieldCurve},
    };

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Settlement method \"" << s << "\" not recognized");
    }
}


Exercise::Type parseExerciseType(const std::string& s) {
    static map<string, Exercise::Type> m = {
        {"European", Exercise::European},
        {"Bermudan", Exercise::Bermudan},
        {"American", Exercise::American},
    };

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Exercise type \"" << s << "\" not recognized");
    }
}

Option::Type parseOptionType(const std::string& s) {
    static map<string, Option::Type> m = {{"Put", Option::Put}, {"Call", Option::Call}};

    QL_REQUIRE(!s.empty(), "Option type not given.");
    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Option type \"" << s << "\" not recognized");
    }
}


VolatilityType parseVolatilityQuoteType(const string& s) {

    if (s == "Normal") {
        return Normal;
    } else if (s == "ShiftedLognormal") {
        return ShiftedLognormal;
    } else {
        QL_FAIL("Unknown volatility quote type " << s);
    }
}

CapFloor::Type parseCapFloorType(const string& s) {
    if (s == "Cap") {
        return CapFloor::Cap;
    } else if (s == "Floor") {
        return CapFloor::Floor;
    } else if (s == "Collar") {
        return CapFloor::Collar;
    } else {
        QL_FAIL("Unknown cap floor type " << s);
    }
}

YoYInflationCapFloor::Type parseYoYInflationCapFloorType(const string& s) {
    if (s == "Cap" || s == "YoYInflationCap") {
        return YoYInflationCapFloor::Cap;
    } else if (s == "Floor" || s == "YoYInflationFloor") {
        return YoYInflationCapFloor::Floor;
    } else if (s == "Collar" || s == "YoYInflationCollar") {
        return YoYInflationCapFloor::Collar;
    } else {
        QL_FAIL("Unknown year on year inflation cap floor type " << s);
    }
}


Barrier::Type parseBarrierType(const std::string& s) {
    static map<string, Barrier::Type> type = {{"DownAndIn", Barrier::Type::DownIn},
                                              {"UpAndIn", Barrier::Type::UpIn},
                                              {"DownAndOut", Barrier::Type::DownOut},
                                              {"UpAndOut", Barrier::Type::UpOut},
                                              // Maintain old versions for backwards compatibility
                                              {"Down&In", Barrier::Type::DownIn},
                                              {"Up&In", Barrier::Type::UpIn},
                                              {"Down&Out", Barrier::Type::DownOut},
                                              {"Up&Out", Barrier::Type::UpOut}};

    auto it = type.find(s);
    if (it != type.end()) {
        return it->second;
    } else {
        QL_FAIL("Barrier type \"" << s << "\" not recognized");
    }
}

DoubleBarrier::Type parseDoubleBarrierType(const std::string& s) {
    static map<string, DoubleBarrier::Type> type = {
        {"KnockIn", DoubleBarrier::Type::KnockIn},
        {"KnockOut", DoubleBarrier::Type::KnockOut},
        {"KIKO", DoubleBarrier::Type::KIKO},
        {"KOKI", DoubleBarrier::Type::KOKI},
    };

    auto it = type.find(s);
    if (it != type.end()) {
        return it->second;
    } else {
        QL_FAIL("DoubleBarrier type \"" << s << "\" not recognized");
    }
}


QuantExt::CdsOption::StrikeType parseCdsOptionStrikeType(const string& s) {
    using ST = QuantExt::CdsOption::StrikeType;
    if (s == "Spread") {
        return ST::Spread;
    } else if (s == "Price") {
        return ST::Price;
    } else {
        QL_FAIL("CdsOption::StrikeType \"" << s << "\" not recognized");
    }
}

Average::Type parseAverageType(const std::string& s) {
    if (s == "Arithmetic") {
        return Average::Type::Arithmetic;
    } else if (s == "Geometric") {
        return Average::Type::Geometric;
    } else {
        QL_FAIL("Average::Type '" << s << "' not recognized. Should be Arithmetic or Geometric");
    }
}

QuantExt::BondIndex::PriceQuoteMethod parsePriceQuoteMethod(const std::string& s) {
    if (s == "CurrencyPerUnit")
        return QuantExt::BondIndex::PriceQuoteMethod::CurrencyPerUnit;
    else if (s == "PercentageOfPar")
        return QuantExt::BondIndex::PriceQuoteMethod::PercentageOfPar;
    else {
        QL_FAIL("PriceQuoteMethod '" << s << "' not recognized. Expected CurrencyPerUnit or PercentageOfPar.");
    }
}

std::ostream& operator<<(std::ostream& os, QuantExt::BondIndex::PriceQuoteMethod p) {
    if (p == QuantExt::BondIndex::PriceQuoteMethod::PercentageOfPar)
        os << "PercentageOfPar";
    else if (p == QuantExt::BondIndex::PriceQuoteMethod::CurrencyPerUnit)
        os << "CurrencyPerUnit";
    else
        os << "Unknown PriceQuoteMethod (" << static_cast<int>(p) << ")";
    return os;
}


std::ostream& operator<<(std::ostream& os, Exercise::Type type) {
    if (type == Exercise::European) {
        os << "European";
    } else if (type == Exercise::Bermudan) {
        os << "Bermudan";
    } else if (type == Exercise::American) {
        os << "American";
    } else {
        QL_FAIL("Exercise::Type (" << static_cast<int>(type)
                                   << " not recognized. Expected 'European', 'Bermudan', or 'American'.");
    }

    return os;
}


} // namespace data
} // namespace ore
