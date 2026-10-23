/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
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

/*! \file ored/portfolio/instrumentwrapper.hpp
    \brief Base class for wrapper of QL instrument, used to store "state" of trade under each scenario
    \ingroup tradedata
*/

#pragma once

#include <ored/portfolio/cashflowutils.hpp>

#include <ql/any.hpp>
#include <ql/shared_ptr.hpp>
#include <ql/time/date.hpp>

#include <map>
#include <utility>
#include <vector>

namespace QuantLib {
class Instrument;
class Currency;
}

namespace ore {
namespace data {

using QuantLib::Real;

class EngineFactory;
class EngineBuilder;
class PremiumData;

//! Instrument Wrapper
/*!
  Wrap Instrument base class
  Derived classes should
  - store instrument "state" for each scenario
  - adjust the instrument pricing formula to account for state

  \ingroup tradedata
*/
class InstrumentWrapper {
public:
    InstrumentWrapper() = default;
    InstrumentWrapper(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst, const Real multiplier = 1.0,
        const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments =
            std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>(),
        const std::vector<Real>& additionalMultipliers = std::vector<Real>(), std::vector<LegInfo> legInfo = {});

    virtual ~InstrumentWrapper() {}

    //! Initialise with the given date grid
    virtual void initialise(const std::vector<QuantLib::Date>& dates) = 0;

    //! reset is called every time a new path is about to be priced.
    /*! For path dependent Wrappers, this is when internal state should be reset
     */
    virtual void reset() = 0;

    //! Return the NPV of this instrument
    virtual QuantLib::Real NPV() const = 0;

    //! Return the additional results of this instrument
    virtual const std::map<std::string, QuantLib::ext::any>& additionalResults() const = 0;

    QuantLib::Real additionalInstrumentsNPV() const;

    //! call update on enclosed instrument(s)
    virtual void updateQlInstruments();

    //! is it an Option?
    virtual bool isOption();

    //! Inspectors
    //@{
    /*! The "QuantLib" instrument
        Pass true if you trigger a calculation on the returned instrument and want to record
        the timing for that calculation. If in doubt whether a calculation is triggered, pass false. */
    QuantLib::ext::shared_ptr<QuantLib::Instrument> qlInstrument(const bool calculate = false) const;

    /*! The multiplier */
    Real multiplier() const;

    /*! multiplier to be applied on top of multiplier(), e.g. -1 for short options  */
    virtual Real multiplier2() const;

    /*! additional instruments */
    const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments() const;

    /*! multipliers for additional instruments */
    const std::vector<Real>& additionalMultipliers() const;
    //@}

    //! Get cumulative timing spent on pricing
    unsigned long long getCumulativePricingTime() const;

    //! Get number of pricings
    std::size_t getNumberOfPricings() const;

    //! Reset pricing statistics
    void resetPricingStats() const;

    //! Get the leg info
    const std::vector<LegInfo>& legInfo() const { return legInfo_; }
    void setLegInfo(std::vector<LegInfo> legInfo) { legInfo_ = std::move(legInfo); }

    /*! Project instrument cashflows. The optional NPV currency resolves engine results without a currency;
        discountCurve overrides the market discount curve for reporting. */
    virtual std::vector<TradeCashflowReportData> cashflows(const std::string& baseCurrency,
                                                           const QuantLib::ext::shared_ptr<ore::data::Market>& market,
                                                           const std::string& configuration,
                                                           const bool includePastCashflows,
                                                           const CashflowWindow* window = nullptr,
                                                           const CashflowDataMode mode = CashflowDataMode::Report,
                                                           const std::string& npvCurrency = {},
                                                           const std::string& discountCurve = {}) const;

    // Utility to add premiums such that they are taken into account in pricing and cash flow projection.
    // For example, an option premium flow is not covered by the underlying option instrument in
    // QuantLib and needs to be represented separately. This is done by inserting it as an additional instrument
    // into the InstrumentWrapper. This utility creates the additional instrument. The returned date is the latest
    // premium payment date added.
    Date addPremiums(const Real tradeMultiplier, const PremiumData& premiumData, const Real premiumMultiplier,
        const QuantLib::Currency& tradeCurrency, const std::string& discountCurve,
        const QuantLib::ext::shared_ptr<EngineFactory>& factory, const std::string& configuration,
        const QuantLib::ext::shared_ptr<EngineBuilder>& originatingBuilder = nullptr);

protected:
    QuantLib::ext::shared_ptr<QuantLib::Instrument> instrument_;
    Real multiplier_ = 1.0;
    std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>> additionalInstruments_;
    std::vector<Real> additionalMultipliers_;
    std::vector<LegInfo> legInfo_;

    // all NPV calls to be logged in the timings should go through this method
    Real getTimedNPV(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& instr) const;
    Real getTimedNPV(const QuantLib::ext::shared_ptr<InstrumentWrapper>& instr) const;

    mutable std::size_t numberOfPricings_ = 0;
    mutable unsigned long long cumulativePricingTime_ = 0;
};

//! Vanilla Instrument Wrapper
/*!
  Derived from InstrumentWrapper
  Used for any non path-dependent trades

  \ingroup tradedata
*/
class VanillaInstrument : public InstrumentWrapper {
public:
    VanillaInstrument(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst, const Real multiplier = 1.0,
                      const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments =
                          std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>(),
                      const std::vector<Real>& additionalMultipliers = std::vector<Real>(),
                      std::vector<LegInfo> legInfo = {});

    void initialise(const std::vector<QuantLib::Date>&) override{};
    void reset() override {}

    QuantLib::Real NPV() const override;
    const std::map<std::string, QuantLib::ext::any>& additionalResults() const override;
};

} // namespace data
} // namespace ore
