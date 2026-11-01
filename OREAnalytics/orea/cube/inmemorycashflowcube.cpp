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

#include <orea/cube/inmemorycashflowcube.hpp>

namespace ore {
namespace analytics {

InMemoryCashflowCube::InMemoryCashflowCube(const std::set<std::string>& ids, const std::vector<QuantLib::Date>& dates,
                                         QuantLib::Size samples)
    : dates_(dates), samples_(samples), data_(dates_.size() + 1, std::vector<std::set<Flow>*>(ids.size())) {
    for (QuantLib::Size i = 1; i < dates_.size(); ++i)
        QL_REQUIRE(dates_[i - 1] < dates_[i], "InMemoryCashflowCube: bucket dates must be strictly increasing");
    QuantLib::Size pos = 0;
    for (const auto& id : ids) {
        idIdx_[id] = pos++;
    }
}

InMemoryCashflowCube::~InMemoryCashflowCube() {
    for (auto& v : data_)
        for (auto p : v)
            if (p)
                delete[] p;
}

QuantLib::Size InMemoryCashflowCube::numIds() const { return idIdx_.size(); }

QuantLib::Size InMemoryCashflowCube::numDates() const { return dates_.size(); }

QuantLib::Size InMemoryCashflowCube::samples() const { return samples_; }

const std::map<std::string, QuantLib::Size>& InMemoryCashflowCube::idsAndIndexes() const { return idIdx_; }

const std::vector<QuantLib::Date>& InMemoryCashflowCube::dates() const { return dates_; }

const std::set<CashflowCube::Flow>& InMemoryCashflowCube::get(QuantLib::Size i, QuantLib::Size j, QuantLib::Size k) const {
    static const std::set<Flow> empty;
    this->check(i, j, k);
    if (data_[j][i] == nullptr)
        return empty;
    else
        return data_[j][i][k];
}

void InMemoryCashflowCube::set(const Flow& value, QuantLib::Size i, QuantLib::Size j, QuantLib::Size k) {
    this->check(i, j, k);
    if (value.amount == 0.0)
        return;
    if (data_[j][i] == nullptr) {
        data_[j][i] = new std::set<Flow>[samples_];
    }
    auto& flows = data_[j][i][k];
    if (auto it = flows.find(value); it != flows.end()) {
        it->amount += value.amount;
    } else {
        flows.insert(value);
    }
}

void InMemoryCashflowCube::check(QuantLib::Size i, QuantLib::Size j, QuantLib::Size k) const {
    QL_REQUIRE(i < numIds(), "Out of bounds on ids (i=" << i << ", numIds=" << numIds() << ")");
    QL_REQUIRE(j < numDates() + 1, "Out of bounds on dates (j=" << j << ", numDates=" << numDates() << ")");
    QL_REQUIRE(k < samples(), "Out of bounds on samples (k=" << k << ", samples=" << samples() << ")");
}

} // namespace analytics
} // namespace ore
