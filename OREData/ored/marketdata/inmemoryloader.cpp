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

#include <ored/marketdata/inmemoryloader.hpp>
#include <ored/marketdata/marketdatumparser.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/log.hpp>

#include <boost/algorithm/string.hpp>
#include <boost/archive/binary_iarchive.hpp>
#include <boost/archive/binary_oarchive.hpp>
#include <boost/serialization/base_object.hpp>

using namespace std;
using namespace QuantLib;

namespace ore {
namespace data {

using namespace QuantLib;
using QuantExt::Dividend;
using std::string;
using std::vector;

namespace {

// Helper function used by loadDataFromBuffers below.
void load(InMemoryLoader& loader, const vector<string>& data, bool isMarketDatum, bool implyTodaysFixings,
    Date fixingCutOffDate) {

    string dataType = isMarketDatum ? "market data" : "fixing data";
    LOG("loadDataFromBuffers started with " << dataType << ".");

    // Helper to determine if a fixing should be added or not given its fixing date `d`.
    Date today = Settings::instance().evaluationDate();
    auto shouldAddFixing = [today, imply = implyTodaysFixings, cutoff = fixingCutOffDate](const Date& d) {
        return d < today || (d == today && !imply) || (cutoff != Date() && d <= cutoff);
    };

    // Loop over each line of data, parse it and add it.
    for (string line : data) {

        // Remove all leading and trailing spaces from line.
        boost::trim(line);

        // Skip blank and comment lines.
        if (line.empty() || line[0] == '#')
            continue;

        // Tokenise the line to get the strings: date, name and value.
        vector<string> tokens;
        boost::split(tokens, line, boost::is_any_of(",;\t "), boost::token_compress_on);

        // Parse the string values.
        QL_REQUIRE(tokens.size() == 3, "Invalid line, 3 tokens expected in " << dataType << ": " << line);
        Date date = parseDate(tokens[0]);
        const string& key = tokens[1];
        Real value = parseReal(tokens[2]);

        // Add market datum or fixing.
        if (isMarketDatum) {
            loader.add(date, key, value);
        } else if (shouldAddFixing(date)) {
            loader.addFixing(date, key, value);
        }
    }

    LOG("loadDataFromBuffers completed.");
}

} // namespace

void InMemoryLoader::add(Date date, const string& name, Real value, bool overwrite) {
    insertMarketDatum(date, name, value, overwrite);
}

void InMemoryLoader::add(const ext::shared_ptr<MarketDatum>& md, bool overwrite) {
    insertMarketDatum(md, overwrite);
}

void InMemoryLoader::addFixing(Date date, const string& name, Real value) {
    insertFixing(Fixing(date, name, value));
}

void InMemoryLoader::addDividend(const QuantExt::Dividend& dividend) {
    if (!dividends_.insert(dividend).second) {
        WLOG("Skipped Dividend " << dividend.name << "@" << QuantLib::io::iso_date(dividend.exDate)
                                 << " - this is already present.");
    }
}

template <class Archive>
void InMemoryLoader::serialize(Archive& ar, const unsigned int version) {
    ar & boost::serialization::base_object<StoredLoader>(*this);
}

template void InMemoryLoader::serialize(boost::archive::binary_oarchive& ar, const unsigned int version);
template void InMemoryLoader::serialize(boost::archive::binary_iarchive& ar, const unsigned int version);

void loadDataFromBuffers(InMemoryLoader& loader, const vector<string>& marketData, const vector<string>& fixingData,
    bool implyTodaysFixings, Date fixingCutOffDate) {
    load(loader, marketData, true, implyTodaysFixings, fixingCutOffDate);
    load(loader, fixingData, false, implyTodaysFixings, fixingCutOffDate);
}

} // namespace data
} // namespace ore

BOOST_CLASS_EXPORT_IMPLEMENT(ore::data::InMemoryLoader);
