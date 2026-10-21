/*
 Copyright (C) 2026 AcadiaSoft Inc.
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

/*! \file qle/termstructures/rolleddownyieldtermstructure.hpp
    \brief yield curve rolled down from a fixed reference date yield curve.
    \ingroup termstructures
*/

#pragma once

#include <qle/termstructures/dynamicstype.hpp>
#include <ql/termstructures/yieldtermstructure.hpp>

namespace QuantExt {

/*! Yield term structure rolled down from a fixed reference yield term structure.
 *
 *  This structure is a moving structure and is created mainly to support theta for par yield curves.
 *
 *  It takes a "full" yield term structure that is used for calculations on the original curve reference date.
 *  This is generally a full piecewise yield term structure which may not be set up for a moving evaluation date.
 *  In particular, moving the evaluation date and querying it for a discount factor may lead to errors in the 
 *  bootstrap routine.
 *
 *  It also takes a "flattened" version of the "full" yield term structure which can be queried for discount factors 
 *  after the evaluation date has changed. Any requests to this curve when its reference date has moved forward 
 *  relative to the "full" yield term structure's reference date are "answered" by the "flattened" curve.
 *  In particular, the request for a discount factor accounts for the rolldown setting.
 */
class RolledDownYieldTermStructure : public QuantLib::YieldTermStructure {
public:
    RolledDownYieldTermStructure(
        QuantLib::Handle<QuantLib::YieldTermStructure> fullYtsh,
        QuantLib::Handle<QuantLib::YieldTermStructure> flattenedYtsh,
        YieldCurveRollDown rollDown = YieldCurveRollDown::ForwardForward);

    //! \name TermStructure interface
    //@{
    QuantLib::Date maxDate() const override;
    //@}

    //! \name Observer interface
    //@{
    void deepUpdate() override;
    //@}

    //! \name Inspectors
    //@{
    const QuantLib::Handle<QuantLib::YieldTermStructure>& fullYtsh() const {
        return fullYtsh_;
    }
    const QuantLib::Handle<QuantLib::YieldTermStructure>& flattenedYtsh() const {
        return flattenedYtsh_;
    }
    //@}

private:
    //! \name YieldTermStructure implementation
    //@{
    QuantLib::DiscountFactor discountImpl(QuantLib::Time t) const override;
    //@}

    QuantLib::Handle<QuantLib::YieldTermStructure> fullYtsh_;
    QuantLib::Handle<QuantLib::YieldTermStructure> flattenedYtsh_;
    YieldCurveRollDown rollDown_;
};

} // namespace QuantExt
