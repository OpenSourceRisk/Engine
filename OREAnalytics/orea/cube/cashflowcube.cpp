/*
 Copyright (C) 2026 Quaternion Risk Management Ltd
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

#include <orea/cube/cashflowcube.hpp>

#include <algorithm>
#include <iterator>
#include <tuple>

namespace ore {
namespace analytics {

CashflowCube::CashflowCube() = default;

CashflowCube::~CashflowCube() = default;

bool operator<(const CashflowCube::Flow& a, const CashflowCube::Flow& b) {
    return std::make_tuple(a.ccy, a.amount < 0.0) < std::make_tuple(b.ccy, b.amount < 0.0);
}

std::set<std::string> CashflowCube::ids() const {
    std::set<std::string> result;
    for (const auto& [id, pos] : idsAndIndexes()) {
        result.insert(id);
    }
    return result;
}

QuantLib::Size CashflowCube::index(const std::string& id) const {
    if (const auto& it = idsAndIndexes().find(id); it != idsAndIndexes().end()) {
        return it->second;
    }
    QL_FAIL("CashflowCube can't find an index for id " << id);
}

QuantLib::Size CashflowCube::index(const QuantLib::Date& date) const {
    return std::distance(dates().begin(), std::lower_bound(dates().begin(), dates().end(), date));
}

} // namespace analytics
} // namespace ore
