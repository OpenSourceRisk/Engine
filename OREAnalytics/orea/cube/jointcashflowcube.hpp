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

/*! \file orea/cube/jointcashflowcube.hpp
    \brief join cashflow cubes in terms of stored ids
    \ingroup cube
*/

#pragma once

#include <orea/cube/cashflowcube.hpp>

#include <functional>
#include <tuple>
#include <utility>

namespace ore {
namespace analytics {

class JointCashflowCube : public CashflowCube {
public:
    using Accumulator = std::function<void(Flows&, const Flows&)>;

    //! Join two cubes, optionally selecting a subset of their ids.
    JointCashflowCube(const QuantLib::ext::shared_ptr<CashflowCube>& cube1,
                      const QuantLib::ext::shared_ptr<CashflowCube>& cube2, const std::set<std::string>& ids = {},
                      bool requireUniqueIds = false, Accumulator accumulator = {});

    /*! Join one or more cubes with identical dates and sample counts.
        If ids is empty, all input ids are included, in lexicographic order.
        Otherwise, ids selects the output ids. Duplicate ids are allowed unless requireUniqueIds is true.
        Reads of duplicate ids are combined using accumulator; writes are forwarded to all matching input cubes.
     */
    explicit JointCashflowCube(const std::vector<QuantLib::ext::shared_ptr<CashflowCube>>& cubes,
                               const std::set<std::string>& ids = {}, bool requireUniqueIds = false,
                               Accumulator accumulator = {});

    QuantLib::Size numIds() const override;
    QuantLib::Size numDates() const override;
    QuantLib::Size samples() const override;
    const std::map<std::string, QuantLib::Size>& idsAndIndexes() const override;
    const std::vector<QuantLib::Date>& dates() const override;

    const Flows& get(QuantLib::Size id, QuantLib::Size bucketIndex, QuantLib::Size sample) const override;
    void set(const Flow& value, QuantLib::Size id, QuantLib::Size bucketIndex, QuantLib::Size sample) override;

private:
    const std::vector<std::pair<QuantLib::ext::shared_ptr<CashflowCube>, QuantLib::Size>>&
    cubesAndId(QuantLib::Size id) const;

    const std::vector<QuantLib::ext::shared_ptr<CashflowCube>> cubes_;
    Accumulator accumulator_;
    std::map<std::string, QuantLib::Size> idIdx_;
    std::vector<std::vector<std::pair<QuantLib::ext::shared_ptr<CashflowCube>, QuantLib::Size>>> cubesAndId_;
    mutable std::map<std::tuple<QuantLib::Size, QuantLib::Size, QuantLib::Size>, Flows> aggregatedFlows_;
};

} // namespace analytics
} // namespace ore
