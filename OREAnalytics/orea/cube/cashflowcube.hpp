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
#include <vector>

namespace ore {
namespace analytics {

class CashflowCube {
public:
    struct Flow {
        std::string ccy;             // pay currency
        mutable double amount = 0.0; // positive = inflow, negative = outflow; in-place aggregation must preserve sign
    };
    using Flows = std::set<Flow>;

    CashflowCube();
    virtual ~CashflowCube();

    virtual QuantLib::Size numIds() const = 0;
    virtual QuantLib::Size numDates() const = 0;
    virtual QuantLib::Size samples() const = 0;

    //! Strictly increasing bucket bounds; cashflows are aggregated in (-inf, b0], (b0, b1], ..., (bn, +inf).
    virtual const std::vector<QuantLib::Date>& dates() const = 0;

    //! Get the index of an id
    virtual QuantLib::Size index(const std::string& id) const;

    //! Get the bucket index for a date
    virtual QuantLib::Size index(const QuantLib::Date& date) const;

    //! Get a map of id and their index position in this cube
    virtual const std::map<std::string, QuantLib::Size>& idsAndIndexes() const = 0;

    //! Get a set of all ids in the cube
    std::set<std::string> ids() const;

    //! Get cashflows from the cube
    virtual const Flows& get(QuantLib::Size id, QuantLib::Size bucketIndex, QuantLib::Size sample) const = 0;

    //! Set a value in the cube,
    virtual void set(const Flow& value, QuantLib::Size id, QuantLib::Size date, QuantLib::Size sample) = 0;
};

bool operator<(const CashflowCube::Flow& a, const CashflowCube::Flow& b);

} // namespace analytics
} // namespace ore
