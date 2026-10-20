/*
  Copyright (C) 2017 Quaternion Risk Management Ltd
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

/*! \file ored/portfolio/barrieroptionwrapper.hpp
    \brief Wrapper for option instruments, tracks whether option has been exercised or not
    \ingroup tradedata
*/

#pragma once

#include <ored/portfolio/optionwrapper.hpp>
#include <ql/currency.hpp>
#include <ql/handle.hpp>
#include <ql/instruments/doublebarriertype.hpp>
#include <ql/instruments/barriertype.hpp>
#include <ql/index.hpp>
#include <optional>

namespace QuantLib {
class Quote;
}

namespace ore {
namespace data {
using namespace QuantLib;

//! Barrier Option Wrapper
/*! An Barrier Option Wrapper will exercise whenever the barrier is touched.
    If it is an 'out' option it will pay the rebate value when exercised
 */
class BarrierOptionWrapper : public OptionWrapper {
public:
    BarrierOptionWrapper(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst, const bool isLongOption,
                         const QuantLib::Date& exerciseDate, const QuantLib::Date& settlementDate,
                         const bool isPhysicalDelivery, const QuantLib::ext::shared_ptr<QuantLib::Instrument>& undInst,
                         Barrier::Type barrierType, Handle<Quote> spot, Real rebate, const QuantLib::Currency ccy,
                         const QuantLib::Date& startDate, const QuantLib::ext::shared_ptr<QuantLib::Index>& index,
                         const QuantLib::Calendar& calendar,
                         // multiplier as seen from the option holder
                         const Real multiplier = 1.0,
                         // undMultiplier w.r.t. underlying as seen from the option holder
                         const Real undMultiplier = 1.0,
                         const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments =
                             std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>(),
                         const std::vector<Real>& additionalMultipliers = std::vector<Real>(),
                         const std::optional<bool>& overrideTriggered = std::nullopt,
                         const QuantLib::ext::shared_ptr<QuantLib::Index>& indexLows = nullptr, 
                         const QuantLib::ext::shared_ptr<QuantLib::Index>& indexHighs = nullptr, const int strictBarrier = 0,
                         std::vector<LegInfo> legInfo = {})
        : OptionWrapper(inst, isLongOption, std::vector<QuantLib::Date>(1, exerciseDate),
                        std::vector<QuantLib::Date>(1, settlementDate), isPhysicalDelivery,
                        std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>(1, undInst), multiplier,
                        undMultiplier, additionalInstruments, additionalMultipliers, std::move(legInfo)),
          spot_(spot), barrierType_(barrierType), rebate_(rebate), ccy_(ccy), startDate_(startDate), index_(index),
          overrideTriggered_(overrideTriggered), indexLows_(indexLows), indexHighs_(indexHighs), strictBarrier_(strictBarrier) {
        calendar_ = index ? index->fixingCalendar() : calendar;
        reset();
    }

    const std::map<std::string, QuantLib::ext::any>& additionalResults() const override;
    //virtual bool checkBarrier(Real, bool) const = 0;

protected:
    QuantLib::Real NPV() const override;
    Handle<Quote> spot_;
    Barrier::Type barrierType_;
    Real rebate_;
    const QuantLib::Currency ccy_;
    const QuantLib::Date startDate_;
    QuantLib::ext::shared_ptr<QuantLib::Index> index_;
    QuantLib::Calendar calendar_;
    std::optional<bool> overrideTriggered_;
    QuantLib::ext::shared_ptr<QuantLib::Index> indexLows_;
    QuantLib::ext::shared_ptr<QuantLib::Index> indexHighs_;
    int strictBarrier_;

    virtual bool strikeAtBarrier(Real strike) const = 0;
};

class SingleBarrierOptionWrapper : public BarrierOptionWrapper {
public:
    SingleBarrierOptionWrapper(
        const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst, const bool isLongOption,
        const QuantLib::Date& exerciseDate, const QuantLib::Date& settlementDate, const bool isPhysicalDelivery,
        const QuantLib::ext::shared_ptr<QuantLib::Instrument>& undInst, Barrier::Type barrierType, Handle<Quote> spot,
        Real barrier, Real rebate, const QuantLib::Currency ccy, const QuantLib::Date& startDate,
        const QuantLib::ext::shared_ptr<QuantLib::Index>& index, const QuantLib::Calendar& calendar,
        // multiplier as seen from the option holder
        const Real multiplier = 1.0,
        // undMultiplier w.r.t. underlying as seen from the option holder
        const Real undMultiplier = 1.0,
        const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments =
            std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>(),
        const std::vector<Real>& additionalMultipliers = std::vector<Real>(),
        const std::optional<bool>& overrideTriggered = std::nullopt,
        const QuantLib::ext::shared_ptr<QuantLib::Index>& indexLows = nullptr, 
        const QuantLib::ext::shared_ptr<QuantLib::Index>& indexHighs = nullptr, const int strictBarrier = 0,
        std::vector<LegInfo> legInfo = {})
        : BarrierOptionWrapper(inst, isLongOption, exerciseDate, settlementDate, isPhysicalDelivery, undInst,
                               barrierType, spot, rebate, ccy, startDate, index, calendar, multiplier, undMultiplier,
                               additionalInstruments, additionalMultipliers, overrideTriggered, indexLows, indexHighs, strictBarrier,
                               std::move(legInfo)),
          barrier_(barrier) {}

    bool exercise() const override;

protected:
    Real barrier_;    
    bool strikeAtBarrier(Real strike) const override;
    bool checkBarrier(Real spot) const;
    
};

class DoubleBarrierOptionWrapper : public BarrierOptionWrapper {
public:
    DoubleBarrierOptionWrapper(
        const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst, const bool isLongOption,
        const QuantLib::Date& exerciseDate, const QuantLib::Date& settlementDate, const bool isPhysicalDelivery,
        const QuantLib::ext::shared_ptr<QuantLib::Instrument>& undInst, DoubleBarrier::Type barrierType,
        Handle<Quote> spot, Real barrierLow, Real barrierHigh, Real rebate, const QuantLib::Currency ccy,
        const QuantLib::Date& startDate, const QuantLib::ext::shared_ptr<QuantLib::Index>& index,
        const QuantLib::Calendar& calendar,
        // multiplier as seen from the option holder
        const Real multiplier = 1.0,
        // undMultiplier w.r.t. underlying as seen from the option holder
        const Real undMultiplier = 1.0,
        const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments =
            std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>(),
        const std::vector<Real>& additionalMultipliers = std::vector<Real>(),
        const std::optional<bool>& overrideTriggered = std::nullopt,
        const QuantLib::ext::shared_ptr<QuantLib::Index>& indexLows = nullptr, 
        const QuantLib::ext::shared_ptr<QuantLib::Index>& indexHighs = nullptr, const int strictBarrier = 0,
        std::vector<LegInfo> legInfo = {})
        : BarrierOptionWrapper(
              inst, isLongOption, exerciseDate, settlementDate, isPhysicalDelivery, undInst,
              (barrierType == DoubleBarrier::Type::KnockOut ? Barrier::Type::UpOut : Barrier::Type::UpIn), spot, rebate,
              ccy, startDate, index, calendar, multiplier, undMultiplier, additionalInstruments, additionalMultipliers,
              overrideTriggered, indexLows, indexHighs, strictBarrier, std::move(legInfo)),
          barrierLow_(barrierLow), barrierHigh_(barrierHigh) {
        QL_REQUIRE(barrierType == DoubleBarrier::Type::KnockOut || barrierType == DoubleBarrier::Type::KnockIn,
                   "Invalid barrier type " << barrierType << ". Only KnockOut and KnockIn are supported.");
        QL_REQUIRE(barrierLow < barrierHigh, "barrierLow has to be less than barrierHigh");
    }
    bool exercise() const override;

protected:
    Real barrierLow_;
    Real barrierHigh_;
    bool strikeAtBarrier(Real strike) const override;
    bool checkBarrier(Real spotLow, Real spotHigh, int strictBarrier) const;

};

} // namespace data
} // namespace oreplus
