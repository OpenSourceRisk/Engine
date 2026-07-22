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

/*! \file analyticqgswaptionengine.hpp
    \brief Analytic QG swaption engine
*/

#pragma once

#include <ql/cashflows/fixedratecoupon.hpp>
#include <ql/cashflows/floatingratecoupon.hpp>
#include <ql/instruments/swaption.hpp>
#include <qle/models/qgmodel.hpp>

namespace QuantExt {

class AnalyticMcQGSwaptionEngine : public GenericEngine<Swaption::arguments, Swaption::results> {

public:
    AnalyticMcQGSwaptionEngine(const QuantLib::Handle<QGModel>& model, const Size mcSamples = 2 << 13,
                               const Handle<YieldTermStructure>& discountCurve = Handle<YieldTermStructure>());

    void calculate() const;

private:
    double time(const QuantLib::Date& d) const;
    std::pair<Array, Matrix> calculateTForwardMoments(const Real T0, const Real T, const Array& mT0,
                                                      const Matrix& nuT0) const;

    QuantLib::Handle<QGModel> model_;
    Size mcSamples_;
    QuantLib::ext::shared_ptr<IrQGParametrization> p_;
    Handle<YieldTermStructure> c_;
};

} // namespace QuantExt
