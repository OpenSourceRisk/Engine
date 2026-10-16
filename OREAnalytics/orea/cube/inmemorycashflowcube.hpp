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

/*! \file orea/cube/inmemorycashflowcube.hpp
    \brief cashflow cube storing data in memory
    \ingroup cube
*/

#pragma once

#include <orea/cube/cashflowcube.hpp>

#include <ql/errors.hpp>
#include <ql/types.hpp>

#include <map>
#include <set>
#include <vector>

namespace ore {
namespace analytics {

class InMemoryCashflowCube : public CashflowCube {
public:
    InMemoryCashflowCube(InMemoryCashflowCube&) = delete;
    InMemoryCashflowCube& operator=(InMemoryCashflowCube const&) = delete;

    InMemoryCashflowCube(const std::set<std::string>& ids, const std::set<QuantLib::Date>& dates, QuantLib::Size samples)
        : dates_(dates), samples_(samples), data_(dates_.size() + 1, std::vector<std::set<Flow>*>(ids.size())) {
        QuantLib::Size pos = 0;
        for (const auto& id : ids) {
            idIdx_[id] = pos++;
        }
    }

    ~InMemoryCashflowCube() {
        for (auto& v : data_)
            for (auto p : v)
                if (p)
                    delete[] p;
    }

    QuantLib::Size numIds() const override { return idIdx_.size(); }
    QuantLib::Size numDates() const override { return dates_.size(); }
    QuantLib::Size samples() const override { return samples_; }
    const std::map<std::string, QuantLib::Size>& idsAndIndexes() const override { return idIdx_; }
    const std::set<QuantLib::Date>& dates() const override { return dates_; }

    const std::set<Flow>& get(QuantLib::Size i, QuantLib::Size j, QuantLib::Size k) const override {
        static const std::set<Flow> empty;
        this->check(i, j, k);
        if (data_[j][i] == nullptr)
            return empty;
        else
            return data_[j][i][k];
    }

    void set(const Flow& value, QuantLib::Size i, QuantLib::Size j, QuantLib::Size k) override {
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

private:
    void check(QuantLib::Size i, QuantLib::Size j, QuantLib::Size k) const {
        QL_REQUIRE(i < numIds(), "Out of bounds on ids (i=" << i << ", numIds=" << numIds() << ")");
        QL_REQUIRE(j < numDates() + 1, "Out of bounds on dates (j=" << j << ", numDates=" << numDates() << ")");
        QL_REQUIRE(k < samples(), "Out of bounds on samples (k=" << k << ", samples=" << samples() << ")");
    }

    std::set<QuantLib::Date> dates_;
    QuantLib::Size samples_ = 0;

    // date, id, sample
    std::vector<std::vector<std::set<Flow>*>> data_;

    std::map<std::string, QuantLib::Size> idIdx_;
};

} // namespace analytics
} // namespace ore
