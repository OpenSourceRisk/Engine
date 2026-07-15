/*
 Copyright (C) 2019 Quaternion Risk Management Ltd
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

#pragma once

#include <qle/indexes/bondindex.hpp>
#include <qle/indexes/fxindex.hpp>

#include <ql/handle.hpp>
#include <ql/instrument.hpp>
#include <ql/instruments/bond.hpp>
#include <ql/interestrate.hpp>
#include <ql/position.hpp>
#include <ql/termstructures/yieldtermstructure.hpp>
#include <ql/time/daycounter.hpp>
#include <ql/types.hpp>
#include <ql/time/calendars/weekendsonly.hpp>

namespace QuantExt {
using namespace QuantLib;
// declaration of additional cash flow input struct, which is used to pass additional cash flow leg and its currency to
// the bond TRS engine if needed
struct additionalCashFlowInput {
    std::vector<Leg> additionalCashFlowLeg;
    Currency additionalCFCurrency = Currency();
    Handle<YieldTermStructure> additionalCashflowCurrencyDiscountCurve;
    bool additionalCashflowLegPayer = false;
    additionalCashFlowInput() = default;
};
//! Bond TRS class
class BondTRS : public Instrument {
public:
    class arguments;
    using engine = GenericEngine<BondTRS::arguments, BondTRS::results>;
    using results = BondTRS::results;
    //! Constructor
    BondTRS(const QuantLib::ext::shared_ptr<QuantExt::BondIndex>& bondIndex, const Real bondNotional,
            const Real initialPrice, const std::vector<Leg>& fundingLeg,
            const bool payTotalReturnLeg,
            const std::vector<Date>& valuationDates, const std::vector<Date>& paymentDates,
            const QuantLib::ext::shared_ptr<QuantExt::FxIndex>& fxIndex = nullptr,
            bool payBondCashFlowsImmediately = false, const Currency& fundingCurrency = Currency(),
            const Currency& bondCurrency = Currency(),
            const bool applyFXIndexFixingDays = false,
            const Period& payLagPeriod = Period(), const Calendar& paymentCalendar = WeekendsOnly(),
            std::optional<additionalCashFlowInput> additional = std::nullopt);

    //! \name Instrument interface
    //@{
    bool isExpired() const override;
    void setupArguments(PricingEngine::arguments*) const override;
    //@}

    //! \name Inspectors
    //@{
    const QuantLib::ext::shared_ptr<QuantExt::BondIndex>& bondIndex() const { return bondIndex_; }
    const QuantLib::ext::shared_ptr<QuantExt::FxIndex>& fxIndex() const { return fxIndex_; }
    Real bondNotional() const { return bondNotional_; }
    const std::vector<Leg>& fundingLeg() const { return fundingLeg_; }
    Real initialPrice() const { return initialPrice_; }
    bool payTotalReturnLeg() const { return payTotalReturnLeg_; }
    const Leg& returnLeg() const { return returnLeg_; }
    bool payBondCashFlowsImmediately() const { return payBondCashFlowsImmediately_; }
    const std::vector<Date>& valuationDates() const { return valuationDates_; }
    const std::vector<Date>& paymentDates() const { return paymentDates_; }
    Period paymentLag() const { return paymentLag_; }
    //@}

private:
    /* See Forward Bond on the justification of overriding calculate() here. */
    void calculate() const override;
    QuantLib::ext::shared_ptr<QuantExt::BondIndex> bondIndex_;
    Real bondNotional_;
    Real initialPrice_;
    std::vector<Leg> fundingLeg_;
    std::optional<std::vector<Leg>> additionalCashFlowLeg_;
    bool payTotalReturnLeg_;
    QuantLib::ext::shared_ptr<QuantExt::FxIndex> fxIndex_;
    bool payBondCashFlowsImmediately_;
    Currency fundingCurrency_, bondCurrency_;
    std::optional<Currency> additionalCFCurrency_;
    bool applyFXIndexFixingDays_ = false;
    Period payLagPeriod_;
    Calendar paymentCalendar_;
    std::vector<Date> valuationDates_;
    std::vector<Date> paymentDates_;
    Period paymentLag_;
    std::optional<bool> additionalCashflowLegPayer_;
    std::optional<Handle<YieldTermStructure>> additionalCashflowCurrencyDiscountCurve_;
    //
    Leg returnLeg_;
};

//! \ingroup instruments
class BondTRS::arguments : public virtual PricingEngine::arguments {
public:
    QuantLib::ext::shared_ptr<QuantExt::BondIndex> bondIndex;
    QuantLib::ext::shared_ptr<QuantExt::FxIndex> fxIndex;
    Real bondNotional;
    std::vector<Leg> fundingLeg;
    std::optional<std::vector<Leg>> additionalCashFlowLeg;
    Leg returnLeg;
    bool payTotalReturnLeg;
    bool payBondCashFlowsImmediately;
    Currency fundingCurrency, bondCurrency;
    std::optional<Currency> additionalCFCurrency;
    Period payLagPeriod;
    Calendar paymentCalendar;
    void validate() const override {}
    std::vector<Date> paymentDates;
    std::vector<Date> valuationDates;
    Period paymentLag;
    std::optional<bool> additionalCashflowLegPayer;
    std::optional<Handle<YieldTermStructure>> additionalCashflowCurrencyDiscountCurve;
};

} // namespace QuantExt
