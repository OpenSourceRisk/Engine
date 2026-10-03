/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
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

#include <ored/utilities/riskfactorbasedbuilder.hpp>

#include <ored/utilities/log.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/modelparsers.hpp>

#include <boost/algorithm/string.hpp>

using namespace QuantLib;
using namespace std;

namespace ore {
namespace data {

using QuantExt::CrossAssetModel;

bool operator<(const RiskFactor& lhs, const RiskFactor& rhs) {
    return tie(lhs.type, lhs.name, lhs.index) < tie(rhs.type, rhs.name, rhs.index);
}

bool operator==(const RiskFactor& lhs, const RiskFactor& rhs) {
    return lhs.type == rhs.type && lhs.name == rhs.name && lhs.index == rhs.index;
}

bool operator!=(const RiskFactor& lhs, const RiskFactor& rhs) { return !(lhs == rhs); }

ostream& operator<<(ostream& out, const RiskFactor& f) { return out << f.type << ":" << f.name << ":" << f.index; }

RiskFactor parseRiskFactor(const string& name, const char separator) {

    std::string sep(1, separator);
    vector<string> tokens;
    boost::split(tokens, name, boost::is_any_of(sep));

    QL_REQUIRE(tokens.size() == 2 || tokens.size() == 3,
               "parseRiskFactor(" << name << "): expected 2 or 3 tokens separated by separator ('" << sep
                                  << "'), e.g. 'IR" << sep << "USD' or 'INF" << sep << "UKRPI" << sep << "0'");

    return {parseCamAssetType(tokens[0]), tokens[1],
            static_cast<Size>(tokens.size() == 3 ? parseInteger(tokens[2]) : 0)};
}

RiskFactorBasedBuilder::ProcessInfo
RiskFactorBasedBuilder::createProcessInfo(const vector<string>& ccys, const std::vector<std::string>& inflationIndices,
                                          const std::vector<std::string>& creditNames,
                                          const std::vector<std::string>& equityNames) const {

    // Check the currencies.
    QL_REQUIRE(!ccys.empty(), "At least one currency required to build correlation matrix");
    for (const string& ccy : ccys) {
        QL_REQUIRE(ccy.size() == 3, "Invalid currency code " << ccy);
    }

    // Hold the resulting process information.
    // Supporting a legacy method, assumed that there is 1 factor per process.
    ProcessInfo result;

    // Add process information for each currency.
    for (const string& ccy : ccys) {
        result[CrossAssetModel::AssetType::IR].emplace_back(ccy, 1);
    }

    // Add process information for each FX pair.
    for (Size i = 1; i < ccys.size(); ++i) {
        string ccyPair = ccys[i] + ccys[0];
        result[CrossAssetModel::AssetType::FX].emplace_back(ccyPair, 1);
    }

    // Add process information for inflation indices.
    for (const string& inflationIndex : inflationIndices) {
        result[CrossAssetModel::AssetType::INF].emplace_back(inflationIndex, 1);
    }

    // Add process information for credit names.
    for (const string& creditName : creditNames) {
        result[CrossAssetModel::AssetType::CR].emplace_back(creditName, 1);
    }

    // Add process information for equity names.
    for (const string& equityName : equityNames) {
        result[CrossAssetModel::AssetType::EQ].emplace_back(equityName, 1);
    }

    return result;
}

void RiskFactorBasedBuilder::checkFactor(const RiskFactor& f) const {
    switch (f.type) {
    case CrossAssetModel::AssetType::IR:
        QL_REQUIRE(f.name.size() == 3, "Expected IR factor name to be 3 character currency code but got: " << f.name);
        break;
    case CrossAssetModel::AssetType::FX:
        QL_REQUIRE(f.name.size() == 6, "Expected FX factor name to be 6 character currency pair but got: " << f.name);
        break;
    case CrossAssetModel::AssetType::INF:
    case CrossAssetModel::AssetType::CR:
    case CrossAssetModel::AssetType::EQ:
    case CrossAssetModel::AssetType::COM:
    case CrossAssetModel::AssetType::CrState:
        QL_REQUIRE(!f.name.empty(), "Expected non-empty factor name for factor type " << f.type);
        break;
    default:
        QL_FAIL("Did not recognise factor type " << static_cast<int>(f.type) << ".");
    }
}

} // namespace data
} // namespace ore
