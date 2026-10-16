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

/*! \file orea/cube/cashflowcube.hpp
    \brief The base cashflow cube class
    \ingroup cube
*/

#pragma once

#include <ql/errors.hpp>
#include <ql/shared_ptr.hpp>
#include <ql/time/date.hpp>
#include <ql/types.hpp>

#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace ore {
namespace analytics {

class CashflowCube {
public:
    struct Flow {
        std::string ccy;       // pay currency
        mutable double amount; // positive = inflow, negative = outflow; in-place aggregation must preserve sign
    };

    CashflowCube() = default;
    virtual ~CashflowCube() = default;

    virtual QuantLib::Size numIds() const = 0;
    virtual QuantLib::Size numDates() const = 0;
    virtual QuantLib::Size samples() const = 0;

    //! cashflows are aggregated in buckets (-inf, b0], (b0, b1], ... (b(n-1), b(n)), [b(n), +inf)
    virtual const std::set<QuantLib::Date>& dates() const = 0;

    //! Get the index of an id
    virtual QuantLib::Size index(const std::string& id) const;

    //! Get the bucket index for a date
    virtual QuantLib::Size index(const QuantLib::Date& date) const;

    //! Get a map of id and their index position in this cube
    virtual const std::map<std::string, QuantLib::Size>& idsAndIndexes() const = 0;

    //! Get a set of all ids in the cube
    std::set<std::string> ids() const;

    //! Get cashflows from the cube
    virtual const std::set<Flow>& get(QuantLib::Size id, QuantLib::Size bucketIndex, QuantLib::Size sample) const = 0;

    //! Set a value in the cube,
    virtual void set(const Flow& value, QuantLib::Size id, QuantLib::Size date, QuantLib::Size sample) = 0;
};

// impl

inline bool operator<(const CashflowCube::Flow& a, const CashflowCube::Flow& b) {
    return std::make_tuple(a.ccy, a.amount < 0.0) < std::make_tuple(b.ccy, b.amount < 0.0);
}

inline std::set<std::string> CashflowCube::ids() const {
    std::set<std::string> result;
    for (const auto& [id, pos] : idsAndIndexes()) {
        result.insert(id);
    }
    return result;
}

inline QuantLib::Size CashflowCube::index(const std::string& id) const {
    if (const auto& it = idsAndIndexes().find(id); it != idsAndIndexes().end()) {
        return it->second;
    }
    QL_FAIL("CashflowCube can't find an index for id " << id);
}

inline QuantLib::Size CashflowCube::index(const QuantLib::Date& date) const {
    return std::distance(dates().begin(), dates().lower_bound(date));
}

} // namespace analytics
} // namespace ore
