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

#pragma once

#include <ored/marketdata/loader.hpp>
#include <ored/marketdata/fixings.hpp>

#include <qle/indexes/dividendmanager.hpp>

#include <ql/shared_ptr.hpp>
#include <ql/time/date.hpp>
#include <ql/types.hpp>

#include <boost/serialization/access.hpp>
#include <boost/serialization/export.hpp>

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ore {
namespace data {

class MarketDatum;
class Wildcard;

using MarketDatumSet = std::set<QuantLib::ext::shared_ptr<MarketDatum>, SharedPtrMarketDatumComparator>;
using MarketDatumMap = std::map<QuantLib::Date, MarketDatumSet>;

class StoredLoader : public Loader {
public:
    using Loader::get;

    //! \name Loader interface
    //@{
    std::vector<QuantLib::ext::shared_ptr<MarketDatum>> loadQuotes(const QuantLib::Date& d) const override;

    QuantLib::ext::shared_ptr<MarketDatum> tryGet(const std::string& name, const QuantLib::Date& d) const override;

    std::set<QuantLib::ext::shared_ptr<MarketDatum>> get(const std::set<std::string>& names,
        const QuantLib::Date& asof) const override;

    std::set<QuantLib::ext::shared_ptr<MarketDatum>> get(const Wildcard& wildcard,
        const QuantLib::Date& asof) const override;

    std::set<Fixing> loadFixings() const override;

    std::set<QuantExt::Dividend> loadDividends() const override;

    bool hasQuotes(const QuantLib::Date& d) const override;

    std::set<QuantLib::Date> asofDates() const override;
    //@}

    // Clear all stored market data, dividends and fixings.
    void reset();

protected:
    // These methods can be exposed or used internally by derived classes.
    void insertMarketDatum(const QuantLib::Date& date, const std::string& name,
        QuantLib::Real value, bool overwrite = false);
    void insertMarketDatum(const QuantLib::ext::shared_ptr<MarketDatum>& md, bool overwrite = false);
    void insertFixing(const Fixing& fixing);
    void insertDividend(const QuantExt::Dividend& dividend);

    MarketDatumMap data_;
    std::set<Fixing> fixings_;
    std::set<QuantExt::Dividend> dividends_;

private:
    //! Serialization
    friend class boost::serialization::access;
    template <class Archive> void serialize(Archive& ar, const unsigned int version);
};

} // namespace data
} // namespace ore

BOOST_CLASS_EXPORT_KEY(ore::data::StoredLoader);
