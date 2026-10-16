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

    InMemoryCashflowCube(const std::set<std::string>& ids, const std::set<QuantLib::Date>& dates, QuantLib::Size samples);

    ~InMemoryCashflowCube() override;

    QuantLib::Size numIds() const override;
    QuantLib::Size numDates() const override;
    QuantLib::Size samples() const override;
    const std::map<std::string, QuantLib::Size>& idsAndIndexes() const override;
    const std::set<QuantLib::Date>& dates() const override;

    using CashflowCube::index;

    QuantLib::Size index(const QuantLib::Date& date) const override;

    const std::set<Flow>& get(QuantLib::Size i, QuantLib::Size j, QuantLib::Size k) const override;

    void set(const Flow& value, QuantLib::Size i, QuantLib::Size j, QuantLib::Size k) override;

private:
    void check(QuantLib::Size i, QuantLib::Size j, QuantLib::Size k) const;

    std::set<QuantLib::Date> dates_;
    std::map<QuantLib::Date, QuantLib::Size> dateIdx_;
    QuantLib::Size samples_ = 0;

    // date, id, sample
    std::vector<std::vector<std::set<Flow>*>> data_;

    std::map<std::string, QuantLib::Size> idIdx_;
};

} // namespace analytics
} // namespace ore
