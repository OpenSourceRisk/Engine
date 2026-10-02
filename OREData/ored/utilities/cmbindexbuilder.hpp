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

/*! \file ored/utilities/cmbindexbuilder.hpp
    \brief Interface for building a constant maturity bond index
    \ingroup utilities
*/

#pragma once

#include <ored/portfolio/bond.hpp>

#include <qle/indexes/bondindex.hpp>

namespace ore {
namespace data {

class EngineFactory;
class BondYieldConvention;

//! Builds ConstantMaturityBondIndex objects with a forward-starting underlying bond.
/*! A separate underlying bond is required for each fixing date, because the index can only be queried for a
    (projected) fixing at its underlying bond's start date. This builder caches the static bond reference data and
    conventions once and constructs the index with the appropriate forward-starting bond on demand.
    \ingroup utilities
*/
class CMBIndexBuilder {
public:
    //! \p cmbIndexName is the generic bond id, e.g. CMB-US-CMT-5Y. The \p engineFactory is used to build and price
    //! the underlying bond so that the index can compute yields.
    CMBIndexBuilder(const std::string& cmbIndexName, const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory,
                    const bool hasCreditRisk = true);

    //! Build the ConstantMaturityBondIndex whose underlying bond starts on \p fixingDate.
    QuantLib::ext::shared_ptr<QuantExt::ConstantMaturityBondIndex> bondIndex(const QuantLib::Date& fixingDate) const;

private:
    QuantLib::ext::shared_ptr<EngineFactory> engineFactory_;
    bool hasCreditRisk_;
    std::string securityFamily_;
    QuantLib::Period underlyingPeriod_;
    QuantLib::ext::shared_ptr<BondYieldConvention> conv_;
    QuantLib::Size bondSettlementDays_;
    QuantLib::Currency bondCurrency_;
    QuantLib::Calendar bondCalendar_;
    QuantLib::DayCounter bondDayCounter_;
    QuantLib::BusinessDayConvention bondConvention_;
    bool bondEndOfMonth_;
    QuantLib::Frequency bondFrequency_;
    mutable std::map<QuantLib::Date, QuantLib::ext::shared_ptr<QuantExt::ConstantMaturityBondIndex>> cache_;
};

} // namespace data
} // namespace ore
