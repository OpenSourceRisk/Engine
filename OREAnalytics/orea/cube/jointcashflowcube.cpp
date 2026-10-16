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
                                   const std::set<std::string>& ids)
    : JointCashflowCube(std::vector<QuantLib::ext::shared_ptr<CashflowCube>>{cube1, cube2}, ids) {}

JointCashflowCube::JointCashflowCube(const std::vector<QuantLib::ext::shared_ptr<CashflowCube>>& cubes,
                                   const std::set<std::string>& ids)
    : cubes_(cubes) {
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
        const QuantLib::Size pos = cubeAndId_.size();
        for (const auto& cube : cubes_) {
            const auto it = cube->idsAndIndexes().find(id);
            if (it != cube->idsAndIndexes().end()) {
                QL_REQUIRE(cubeAndId_.size() == pos,
                           "JointCashflowCube: input cubes have duplicate id '" << id << "'");
                cubeAndId_.emplace_back(cube, it->second);
            }
        }
        QL_REQUIRE(cubeAndId_.size() > pos, "JointCashflowCube: no input cube for id '" << id << "'");
        idIdx_[id] = pos;
    }
}

QuantLib::Size JointCashflowCube::numIds() const { return idIdx_.size(); }

QuantLib::Size JointCashflowCube::numDates() const { return cubes_[0]->numDates(); }

QuantLib::Size JointCashflowCube::samples() const { return cubes_[0]->samples(); }

const std::map<std::string, QuantLib::Size>& JointCashflowCube::idsAndIndexes() const { return idIdx_; }

const std::vector<QuantLib::Date>& JointCashflowCube::dates() const { return cubes_[0]->dates(); }

const std::pair<QuantLib::ext::shared_ptr<CashflowCube>, QuantLib::Size>&
JointCashflowCube::cubeAndId(QuantLib::Size id) const {
    QL_REQUIRE(id < cubeAndId_.size(),
               "JointCashflowCube: id (" << id << ") out of range, have " << cubeAndId_.size() << " ids");
    return cubeAndId_[id];
}

const std::set<CashflowCube::Flow>& JointCashflowCube::get(QuantLib::Size id, QuantLib::Size bucketIndex,
                                                        QuantLib::Size sample) const {
    const auto& [cube, index] = cubeAndId(id);
    return cube->get(index, bucketIndex, sample);
}

void JointCashflowCube::set(const Flow& value, QuantLib::Size id, QuantLib::Size bucketIndex, QuantLib::Size sample) {
    const auto& [cube, index] = cubeAndId(id);
    cube->set(value, index, bucketIndex, sample);
}

} // namespace analytics
} // namespace ore
