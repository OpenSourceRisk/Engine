/*
 Copyright (C) 2022 Quaternion Risk Management Ltd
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

/*! \file ored/portfolio/types.hpp
    \brief payment lag
    \ingroup portfolio
*/

#pragma once

#include <ql/types.hpp>
#include <variant>

namespace ore {
namespace data {

using PaymentLag = std::variant<QuantLib::Period, QuantLib::Integer>;

inline QuantLib::Period paymentLagPeriod(const PaymentLag& paymentLag) {
    if (const auto* p = std::get_if<QuantLib::Period>(&paymentLag))
        return *p;
    return QuantLib::Period(std::get<QuantLib::Integer>(paymentLag), QuantLib::Days);
}

inline QuantLib::Integer paymentLagDays(const PaymentLag& paymentLag) {
    if (const auto* n = std::get_if<QuantLib::Integer>(&paymentLag))
        return *n;
    return static_cast<QuantLib::Integer>(QuantLib::days(std::get<QuantLib::Period>(paymentLag)));
}

} // namespace data
} // namespace ore
