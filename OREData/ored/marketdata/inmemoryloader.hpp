/*
 Copyright (C) 2018 Quaternion Risk Management Ltd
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

#include <ored/marketdata/storedloader.hpp>

#include <qle/indexes/dividendmanager.hpp>

#include <ql/shared_ptr.hpp>
#include <ql/time/date.hpp>
#include <ql/types.hpp>

#include <boost/serialization/access.hpp>
#include <boost/serialization/export.hpp>

#include <string>
#include <utility>
#include <vector>

namespace ore {
namespace data {

class MarketDatum;

class InMemoryLoader : public StoredLoader {
public:
    // Construct a market datum from `date`, `name` and `value` and add it to the loader.
    virtual void add(QuantLib::Date date, const std::string& name, QuantLib::Real value, bool overwrite = false);

    // Add the given market datum, `md`, to the loader.
    virtual void add(const QuantLib::ext::shared_ptr<MarketDatum>& md, bool overwrite = false);

    // Construct a fixing from `date`, `name` and `value` and add it to the loader.
    virtual void addFixing(QuantLib::Date date, const std::string& name, QuantLib::Real value);

    // Add the given `dividend` to the loader.
    virtual void addDividend(const QuantExt::Dividend& dividend);

private:
    //! Serialization
    friend class boost::serialization::access;
    template <class Archive> void serialize(Archive& ar, const unsigned int version);
};

//! Utility function for loading vectors of market quotes and fixings into an InMemoryLoader.
//! This function throws on bad data.
void loadDataFromBuffers(
    //! The loader that will be populated.
    InMemoryLoader& loader,
    //! QuantLib::Date Key Value in a single std::string, separated by blanks, tabs, colons or commas.
    const std::vector<std::string>& marketData,
    //! QuantLib::Date Index Fixing in a single std::string, separated by blanks, tabs, colons or commas.
    const std::vector<std::string>& fixingData,
    //! Enable or disable implying today's fixings.
    bool implyTodaysFixings = false,
    //! Load fixings up to this date.
    QuantLib::Date fixingCutOffDate = QuantLib::Date());

} // namespace data
} // namespace ore

BOOST_CLASS_EXPORT_KEY(ore::data::InMemoryLoader);
