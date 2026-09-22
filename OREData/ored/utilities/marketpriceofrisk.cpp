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

#include <ored/utilities/marketpriceofrisk.hpp>

#include <ored/utilities/log.hpp>
#include <ored/utilities/parsers.hpp>

#include <qle/math/kendallrankcorrelation.hpp>
x
#include <ql/quotes/derivedquote.hpp>
#include <ql/quotes/simplequote.hpp>

using namespace QuantLib;
using namespace std;

namespace {

string invertFx(const string& ccyPair) {
    QL_REQUIRE(ccyPair.size() == 6, "invertFx: Expected currency pair to be 6 characters but got: " << ccyPair);
    return ccyPair.substr(3, 3) + ccyPair.substr(0, 3);
}

} // namespace

namespace ore {
namespace data {

using QuantExt::CrossAssetModel;

void MarketPriceOfRiskVectorBuilder::reset() { marketPriceOfRisk_.clear(); }

QuantLib::Array MarketPriceOfRiskVectorBuilder::marketPriceOfRiskVector(const ProcessInfo& processInfo) const {

    // Get the dimension of the array to create and create the list of factors.
    Size dim = 0;
    vector<RiskFactor> factors;
    for (const auto& kv : processInfo) {
        for (const auto& p : kv.second) {
            dim += p.second;
            for (Size i = 0; i < p.second; ++i) {
                factors.push_back({kv.first, p.first, i});
            }
        }
    }

    // Start with an array containing 0.0
    Array marketPriceOfRisk(dim, 0.0);

    // Populate all of the off-diagonal elements
    for (Size i = 0; i < dim; ++i) {
        marketPriceOfRisk[i] = getMarketPriceOfRisk(factors[i]);
    }

    return marketPriceOfRisk;
}

QuantLib::Real MarketPriceOfRiskVectorBuilder::getMarketPriceOfRisk(const RiskFactor& f) const {

    // If we have the correlation via direct lookup, return it.
    if (auto it = marketPriceOfRisk_.find(f); it != marketPriceOfRisk_.end())
        return it->second;

    // If factor is FX, look for inverse
    // Note: This assumes that the market price of risk of the inverse pair is given w.r.t.
    // the simulation base currency as well.
    if (f.type == CrossAssetModel::AssetType::FX) {
        RiskFactor invf{CrossAssetModel::AssetType::FX, invertFx(f.name), f.index};
        auto it = marketPriceOfRisk_.find(invf);
        if (it != marketPriceOfRisk_.end())
            return -it->second;
    }

    // If we still haven't found anything, return a market price of risk of 0.
    return 0.0;
}

} // namespace data
} // namespace ore
