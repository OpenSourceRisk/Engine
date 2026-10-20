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

#include <orea/cube/jointcashflowcube.hpp>

namespace ore {
namespace analytics {

JointCashflowCube::JointCashflowCube(const QuantLib::ext::shared_ptr<CashflowCube>& cube1,
                                   const QuantLib::ext::shared_ptr<CashflowCube>& cube2,
                                   const std::set<std::string>& ids, bool requireUniqueIds, Accumulator accumulator)
    : JointCashflowCube(std::vector<QuantLib::ext::shared_ptr<CashflowCube>>{cube1, cube2}, ids, requireUniqueIds,
                        std::move(accumulator)) {}

JointCashflowCube::JointCashflowCube(const std::vector<QuantLib::ext::shared_ptr<CashflowCube>>& cubes,
                                   const std::set<std::string>& ids, bool requireUniqueIds, Accumulator accumulator)
    : cubes_(cubes), accumulator_(std::move(accumulator)) {
    if (!accumulator_) {
        accumulator_ = [](Flows& accumulated, const Flows& input) {
            for (const auto& flow : input) {
                if (auto it = accumulated.find(flow); it != accumulated.end())
                    it->amount += flow.amount;
                else
                    accumulated.insert(flow);
            }
        };
    }

    QL_REQUIRE(!cubes_.empty(), "JointCashflowCube: at least one cube must be given");
    for (QuantLib::Size i = 0; i < cubes_.size(); ++i) {
        QL_REQUIRE(cubes_[i], "JointCashflowCube: null input cube #" << i);
        QL_REQUIRE(cubes_[i]->dates() == cubes_[0]->dates(),
                   "JointCashflowCube: dates do not match for cube #" << i);
        QL_REQUIRE(cubes_[i]->samples() == cubes_[0]->samples(),
                   "JointCashflowCube: samples do not match for cube #" << i);
    }

    std::set<std::string> allIds = ids;
    if (ids.empty()) {
        for (const auto& cube : cubes_) {
            for (const auto& [id, index] : cube->idsAndIndexes())
                allIds.insert(id);
        }
    }
    for (const auto& id : allIds) {
        std::vector<std::pair<QuantLib::ext::shared_ptr<CashflowCube>, QuantLib::Size>> sources;
        for (const auto& cube : cubes_) {
            const auto it = cube->idsAndIndexes().find(id);
            if (it != cube->idsAndIndexes().end())
                sources.emplace_back(cube, it->second);
        }
        QL_REQUIRE(!sources.empty(), "JointCashflowCube: no input cube for id '" << id << "'");
        QL_REQUIRE(!requireUniqueIds || sources.size() == 1,
                   "JointCashflowCube: input cubes have duplicate id '" << id << "'");
        idIdx_[id] = cubesAndId_.size();
        cubesAndId_.push_back(std::move(sources));
    }
}

QuantLib::Size JointCashflowCube::numIds() const { return idIdx_.size(); }

QuantLib::Size JointCashflowCube::numDates() const { return cubes_[0]->numDates(); }

QuantLib::Size JointCashflowCube::samples() const { return cubes_[0]->samples(); }

const std::map<std::string, QuantLib::Size>& JointCashflowCube::idsAndIndexes() const { return idIdx_; }

const std::vector<QuantLib::Date>& JointCashflowCube::dates() const { return cubes_[0]->dates(); }

const std::vector<std::pair<QuantLib::ext::shared_ptr<CashflowCube>, QuantLib::Size>>&
JointCashflowCube::cubesAndId(QuantLib::Size id) const {
    QL_REQUIRE(id < cubesAndId_.size(),
               "JointCashflowCube: id (" << id << ") out of range, have " << cubesAndId_.size() << " ids");
    return cubesAndId_[id];
}

const CashflowCube::Flows& JointCashflowCube::get(QuantLib::Size id, QuantLib::Size bucketIndex,
                                                  QuantLib::Size sample) const {
    const auto& sources = cubesAndId(id);
    if (sources.size() == 1)
        return sources.front().first->get(sources.front().second, bucketIndex, sample);

    auto& result = aggregatedFlows_[std::make_tuple(id, bucketIndex, sample)];
    result.clear();
    for (const auto& [cube, cubeId] : sources)
        accumulator_(result, cube->get(cubeId, bucketIndex, sample));
    return result;
}

void JointCashflowCube::set(const Flow& value, QuantLib::Size id, QuantLib::Size bucketIndex, QuantLib::Size sample) {
    for (const auto& [cube, cubeId] : cubesAndId(id))
        cube->set(value, cubeId, bucketIndex, sample);
    aggregatedFlows_.erase(std::make_tuple(id, bucketIndex, sample));
}

} // namespace analytics
} // namespace ore
