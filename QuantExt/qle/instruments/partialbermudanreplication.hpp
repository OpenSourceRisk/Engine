/*
 Copyright (C) 2026 AcadiaSoft, Inc.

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

#pragma once

#include <qle/instruments/multilegoption.hpp>

namespace QuantExt {

/*! Generate the ordinary Bermudan basket replicating a partial Bermudan swaption.
    Note: the passed legs will be unregistered with their coupon pricers. Therefore it is important that the
    legs passed into this method are not used in other contexts, where registration with the coupon pricer
    is important. */
std::vector<QuantLib::ext::shared_ptr<MultiLegOption>> generatePartialBermudanReplication(
    const std::vector<QuantLib::Leg>& legs, const std::vector<bool>& payer,
    const std::vector<QuantLib::Currency>& currency, const std::vector<QuantLib::Real>& lowerNotionalBounds,
    const std::vector<QuantLib::Date>& lowerNotionalBoundStartDates,
    const std::vector<QuantLib::Date>& exerciseDates,
    const QuantLib::Real initialNotional = QuantLib::Null<QuantLib::Real>());

} // namespace QuantExt
