/*
 Copyright (C) 2015 Peter Caspers
 This file is part of QuantLib, a free-software/open-source library
 for financial quantitative analysts and developers - http://quantlib.org/
 QuantLib is free software: you can redistribute it and/or modify it
 under the terms of the QuantLib license.  You should have received a
 copy of the license along with this program.
 <quantlib-dev@lists.sf.net>. The license is also available online at
 <http://quantlib.org/license.shtml>.
 This program is distributed in the hope that it will be useful, but WITHOUT
 ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 FOR A PARTICULAR PURPOSE.  See the license for more details.
*/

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

/*! \file fxindex.hpp
    \brief FX index class
    \ingroup indexes
*/

#ifndef quantext_fxindex_hpp
#define quantext_fxindex_hpp

#include <ql/currency.hpp>
#include <ql/exchangerate.hpp>
#include <ql/handle.hpp>
#include <ql/termstructures/yieldtermstructure.hpp>
#include <ql/time/calendar.hpp>
#include <qle/indexes/eqfxindexbase.hpp>
#include <qle/time/fxdategeneration.hpp>

namespace QuantExt {

using namespace QuantLib;

/*!
 * Internal base class providing the common implementation shared by \ref FxRateQuote and \ref FxSpotQuote.
 */
class FxQuoteBase : public Quote, public Observer, public NotificationFinalizer {
public:
    //! \name Quote interface
    //@{
    Real value() const override;
    bool isValid() const override;
    //@}

    //! \name Observer interface
    //@{
    void update() override;
    //@}

    //! \name NotificationFinalizer interface
    //@{
    void finalizeNotification() override;
    //@}

protected:
    enum class Conversion {
        ToTodaysRate,
        ToSpotRate
    };

    FxQuoteBase(
        Handle<Quote> quote,
        Handle<YieldTermStructure> sourceYts,
        Handle<YieldTermStructure> targetYts,
        Natural fixingDays,
        Calendar fixingCalendar,
        ext::optional<FxSettlementConvention> settlementConvention,
        Conversion conversion);

private:
    void calculate() const;
    mutable Real value_ = Null<Real>();
    Handle<Quote> quote_;
    Handle<YieldTermStructure> sourceYts_;
    Handle<YieldTermStructure> targetYts_;
    Natural fixingDays_;
    Calendar fixingCalendar_;
    ext::optional<FxSettlementConvention> settlementConvention_;
    Conversion conversion_;
};

/*!
 * Takes a spot FX quote and term structures in order to return an FX quote for settlement today.
 *
 * For example, spot lag for EUR/USD is two days. This class will take a spot quote giving the number of USD, the 
 * target or domestic currency, per EUR, the source or foreign currency, and its `value()` method will return a quote 
 * giving the number of USD per EUR for settlement today.
 */
class FxRateQuote : public FxQuoteBase {
public:
    /*! Constructor taking a spot FX quote and term structures in order to return an FX quote for settlement today.
        
        \param spotQuote The spot FX quote giving the number of units of target currency per unit of source currency 
                         for settlement at spot date. Spot date is generally greater than today.
        \param sourceYts The source, i.e. foreign, currency yield term structure.
        \param targetYts The target, i.e. domestic, currency yield term structure.
        \param fixingDays The FX spot lag.
        \param fixingCalendar The calendar used for FX spot date generation.
        \param settlementConvention Optional FX settlement convention for more accurate spot date calculations.
                                    If provided, it will be preferred over the \p fixingDays and \p fixingCalendar.
    */
    FxRateQuote(
        Handle<Quote> spotQuote,
        Handle<YieldTermStructure> sourceYts,
        Handle<YieldTermStructure> targetYts,
        Natural fixingDays,
        Calendar fixingCalendar,
        ext::optional<FxSettlementConvention> settlementConvention = ext::nullopt);
};

class FxSpotQuote : public FxQuoteBase {
public:
    /*! Constructor taking a FX quote for immediate settlement, i.e. today, and term structures in order to return an 
        FX quote for settlement at spot.

        \param todaysQuote The FX quote giving the number of units of target currency per unit of source currency for
                         settlement immediately i.e. today.
        \param sourceYts The source, i.e. foreign, currency yield term structure.
        \param targetYts The target, i.e. domestic, currency yield term structure.
        \param fixingDays The FX spot lag.
        \param fixingCalendar The calendar used for FX spot date generation.
        \param settlementConvention Optional FX settlement convention for more accurate spot date calculations.
                                    If provided, it will be preferred over the \p fixingDays and \p fixingCalendar.
    */
    FxSpotQuote(
        Handle<Quote> todaysQuote,
        Handle<YieldTermStructure> sourceYts,
        Handle<YieldTermStructure> targetYts,
        Natural fixingDays,
        Calendar fixingCalendar,
        ext::optional<FxSettlementConvention> settlementConvention = ext::nullopt);
};

/*!
 * Class for an index that gives a published FX rate for a currency pair on a given date.
 * 
 * In earlier versions of FxIndex, there was no `settlementConvention_` member. The `fixingCalendar_` and `fixingDays_`
 * in this case are used to determine the spot date for a given reference date. The `fixingCalendar_` in this case is 
 * also used to give the business days on which the FX rate is published.
 * 
 * In later versions of FxIndex, an optional `settlementConvention_` member was added. When this is provided, it is 
 * used to determine the spot date for a given reference date. The `fixingCalendar_` is used only to give the
 * business days on which the FX rate is published. The `fixingDays_` serves no purpose in this case.
 * 
 * \ingroup indexes
 */
class FxIndex : public EqFxIndexBase {
public:
    /*! FxIndex constructor that does not take an FX spot quote.

        The FX rate when needed is lookup up internally using the `ExchangeRateManager`.

        \param familyName The name of the FX index family e.g. `ECB`, `RBA`, `WMR`, etc.
        \param fixingDays In older versions of the code, used in conjunction with \p fixingCalendar to determine the 
                          spot date, or value date, from a given fixing reference date.
        \param source The source, i.e. foreign, currency.
        \param target The target, i.e. domestic, currency.
        \param fixingCalendar The calendar giving the business days on which the FX index publishes a value. Also, in 
                              older versions of the code, used in conjunction with \p fixingDays to determine the 
                              spot date, or value date, from a given fixing reference date.
        \param sourceYts The yield curve associated with the source currency.
        \param targetYts The yield curve associated with the target currency.
        \param fixingTriangulation A flag indicating if triangulation, among FX indices of the same family, is allowed 
                                   when determining a past FX fixing.
        \param settlementConvention Optional FX settlement convention for more accurate spot date calculations.
                                    If provided, it will be preferred over the \p fixingDays and \p fixingCalendar.
    */
    FxIndex(const std::string& familyName,
        Natural fixingDays,
        const Currency& source,
        const Currency& target,
        const Calendar& fixingCalendar,
        const Handle<YieldTermStructure>& sourceYts = Handle<YieldTermStructure>(),
        const Handle<YieldTermStructure>& targetYts = Handle<YieldTermStructure>(),
        bool fixingTriangulation = false,
        ext::optional<FxSettlementConvention> settlementConvention = ext::nullopt);

    /*! FxIndex constructor that takes an FX spot quote.

        \param familyName The name of the FX index family e.g. `ECB`, `RBA`, `WMR`, etc.
        \param fixingDays In older versions of the code, used in conjunction with \p fixingCalendar to determine the
                          spot date, or value date, from a given fixing reference date.
        \param source The source, i.e. foreign, currency.
        \param target The target, i.e. domestic, currency.
        \param fixingCalendar The calendar giving the business days on which the FX index publishes a value. Also, in
                              older versions of the code, used in conjunction with \p fixingDays to determine the
                              spot date, or value date, from a given fixing reference date.
        \param fxSpot A quote giving the spot FX rate for the FX index currency pair.
        \param sourceYts The yield curve associated with the source currency.
        \param targetYts The yield curve associated with the target currency.
        \param fixingTriangulation A flag indicating if triangulation, among FX indices of the same family, is allowed
                                   when determining a past FX fixing.
        \param settlementConvention Optional FX settlement convention for more accurate spot date calculations.
                                    If provided, it will be preferred over the \p fixingDays and \p fixingCalendar.
    */
    FxIndex(const std::string& familyName,
        Natural fixingDays,
        const Currency& source,
        const Currency& target,
        const Calendar& fixingCalendar,
        Handle<Quote> fxSpot,
        const Handle<YieldTermStructure>& sourceYts = Handle<YieldTermStructure>(),
        const Handle<YieldTermStructure>& targetYts = Handle<YieldTermStructure>(),
        bool fixingTriangulation = true,
        ext::optional<FxSettlementConvention> settlementConvention = ext::nullopt);

    //! \name Index interface
    //@{
    std::string name() const override;
    Calendar fixingCalendar() const override;
    bool isValidFixingDate(const Date& fixingDate) const override;
    Real fixing(const Date& fixingDate, bool forecastTodaysFixing = false) const override;
    //@}

    //! \name Observer interface
    //@{
    void update() override;
    //@}

    //! \name Inspectors
    //@{
    const std::string& familyName() const { return familyName_; }
    Natural fixingDays() const { return fixingDays_; }
    Date fixingDate(const Date& valueDate) const;
    const Currency& sourceCurrency() const { return sourceCurrency_; }
    const Currency& targetCurrency() const { return targetCurrency_; }
    const Handle<YieldTermStructure>& sourceCurve() const { return sourceYts_; }
    const Handle<YieldTermStructure>& targetCurve() const { return targetYts_; }
    //! `fxQuote` returns quote for immediate settlement by default, otherwise for spot settlement.
    const Handle<Quote>& fxQuote(bool withSettlementLag = false) const;
    bool useQuote() const { return useQuote_; }
    const ext::optional<FxSettlementConvention>& settlementConvention() const { return settlementConvention_; }
    //@}

    /*! \name Date calculations */
    virtual Date valueDate(const Date& fixingDate) const;

    //! \name Fixing calculations
    //@{
    //! It can be overridden to implement particular conventions
    virtual Real forecastFixing(const Time& fixingTime) const override;
    virtual Real forecastFixing(const Date& fixingDate) const;
    Real pastFixing(const Date& fixingDate) const override;
    //@}

    //! clone the index, the clone will be linked to the provided handles
    QuantLib::ext::shared_ptr<FxIndex> clone(const Handle<Quote> fxQuote = Handle<Quote>(),
        const Handle<YieldTermStructure>& sourceYts = Handle<YieldTermStructure>(),
        const Handle<YieldTermStructure>& targetYts = Handle<YieldTermStructure>(),
        const std::string& familyName = std::string());

protected:
    std::string familyName_;
    Natural fixingDays_;
    Currency sourceCurrency_;
    Currency targetCurrency_;
    Handle<YieldTermStructure> sourceYts_;
    Handle<YieldTermStructure> targetYts_;
    std::string name_;
    // Spot as quoted in market
    Handle<Quote> fxSpot_;
    // FX rate for immediate settlement i.e. settlement as of today.
    mutable Handle<Quote> fxRate_;
    bool useQuote_;

private:
    Calendar fixingCalendar_;
    bool fixingTriangulation_;
    ext::optional<FxSettlementConvention> settlementConvention_;

    void initialise();

    // Share logic used in `forecastFixing`.
    // Return refernce date, spot date for the reference date and associated spot rate.
    std::tuple<Date, Date, Real> refAndSpot() const;

    // Some helper methods used internally.
    QuantLib::ext::optional<Real> historicalFixing(const std::string& indexName, const Date& fixingDate) const;
    QuantLib::ext::optional<Real> reverseFixing(const Date& fixingDate) const;
    QuantLib::ext::optional<Real> triangulatedFixing(const Date& fixingDate) const;
};

} // namespace QuantExt

#endif
