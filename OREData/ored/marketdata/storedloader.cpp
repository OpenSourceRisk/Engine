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

#include <ored/marketdata/storedloader.hpp>
#include <ored/marketdata/marketdatumparser.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/wildcard.hpp>

#include <boost/archive/binary_iarchive.hpp>
#include <boost/archive/binary_oarchive.hpp>
#include <boost/serialization/base_object.hpp>
#include <boost/serialization/set.hpp>
#include <boost/serialization/utility.hpp>
#include <boost/serialization/vector.hpp>

namespace ore {
namespace data {

using namespace QuantLib;
using QuantExt::Dividend;
using std::pair;
using std::set;
using std::string;
using std::vector;

vector<ext::shared_ptr<MarketDatum>> StoredLoader::loadQuotes(const Date& d) const {
    if (auto it = data_.find(d); it != data_.end())
        return vector<ext::shared_ptr<MarketDatum>>(it->second.begin(), it->second.end());
    return {};
}

ext::shared_ptr<MarketDatum> StoredLoader::tryGet(const string& name, const Date& d) const {

    if (auto it = data_.find(d); it != data_.end()) {
        const auto& dataOnDate = it->second;
        if (auto itDatum = dataOnDate.find(makeKeyMarketDatum(d, name)); itDatum != dataOnDate.end())
            return *itDatum;
    }

    return nullptr;
}

set<ext::shared_ptr<MarketDatum>> StoredLoader::get(const set<string>& names, const Date& asof) const {

    if (auto it = data_.find(asof); it != data_.end()) {
        const auto& dataOnDate = it->second;
        set<ext::shared_ptr<MarketDatum>> result;
        for (const auto& name : names) {
            if (auto itDatum = dataOnDate.find(makeKeyMarketDatum(asof, name)); itDatum != dataOnDate.end())
                result.insert(*itDatum);
        }
        return result;
    }

    return {};
}

set<ext::shared_ptr<MarketDatum>> StoredLoader::get(const Wildcard& wildcard, const Date& asof) const {

    // No wildcard. Treat the pattern as a name and try to get the corresponding MarketDatum.
    // If not found, return an empty set.
    if (!wildcard.hasWildcard()) {
        auto md = tryGet(wildcard.pattern(), asof);
        if (md)
            return {md};
        return {};
    }

    // If there is no data for the requested date, return an empty set.
    auto itDataOnDate = data_.find(asof);
    if (itDataOnDate == data_.end())
        return {};

    // Searh data for the requested date according to the wildcard pattern.
    // If the `prefix` is empty, we search the whole set. If not, we search between lower and upper bounds of the
    // prefix. The lower bound is determined in the `lower_bound` call, while the upper bound is determined by the
    // `break` statement in the loop.
    const auto& dataOnDate = itDataOnDate->second;
    string prefix = wildcard.pattern().substr(0, wildcard.wildcardPos());
    auto it = prefix.empty() ? dataOnDate.begin() : dataOnDate.lower_bound(makeKeyMarketDatum(asof, prefix));

    set<ext::shared_ptr<MarketDatum>> result;
    for (; it != dataOnDate.end(); ++it) {
        const auto& name = (*it)->name();

        if (!prefix.empty() && !name.starts_with(prefix))
            break;

        if (wildcard.isPrefix() || wildcard.matches(name))
            result.insert(*it);
    }
    return result;
}

set<Fixing> StoredLoader::loadFixings() const {
    return fixings_;
}

set<Dividend> StoredLoader::loadDividends() const {
    return dividends_;
}

bool StoredLoader::hasQuotes(const Date& d) const {
    return data_.contains(d);
}

void StoredLoader::insertMarketDatum(const Date& date, const string& name, Real value, bool overwrite) {
    ext::shared_ptr<MarketDatum> md;
    try {
        md = parseMarketDatum(date, name, value);
    } catch (const std::exception& e) {
        WLOG("Failed to parse MarketDatum " << name << ": " << e.what());
        return;
    }
    insertMarketDatum(md, overwrite);
}

void StoredLoader::insertMarketDatum(const ext::shared_ptr<MarketDatum>& md, bool overwrite) {

    if (!md)
        return;

    // The current set of data for the market datum's as-of date.
    // If there is no data for that date, a new set will be created.
    Date asof = md->asofDate();
    auto& dataOnDate = data_[asof];

    // If overwrite is true, we remove any existing market datum with the same name before inserting the new one.
    if (overwrite) {
        if (auto it = dataOnDate.find(makeKeyMarketDatum(asof, md->name())); it != dataOnDate.end())
            dataOnDate.erase(it);
    }

    // Special logic for FX spot quotes.
    pair<bool, string> addFx{true, ""};
    if (md->instrumentType() == MarketDatum::InstrumentType::FX_SPOT &&
        md->quoteType() == MarketDatum::QuoteType::RATE) {

        addFx = checkFxDuplicate(md, asof);
        // We have a reverse quote with name `addFx.second` but the quote `md` is dominant.
        // So, we remove the reverse quote from the set here.
        if (!addFx.second.empty()) {
            if (auto it = dataOnDate.find(makeKeyMarketDatum(asof, addFx.second)); it != dataOnDate.end()) {
                TLOG("Replacing MarketDatum " << addFx.second << " with " << md->name() << " due to FX dominance.");
                dataOnDate.erase(it);
            }
        }
    }

    if ((overwrite || addFx.first) && dataOnDate.insert(md).second) {
        TLOG("Added MarketDatum " << md->name());
    } else if (!overwrite && !addFx.first) {
        WLOG("Skipped MarketDatum " << md->name() << " - dominant FX already present.")
    } else {
        WLOG("Skipped MarketDatum " << md->name() << " - this is already present.");
    }
}

void StoredLoader::insertFixing(const Fixing& fixing) {
    if (!fixings_.insert(fixing).second) {
        WLOG("Skipped fixing " << fixing.name << "@" << io::iso_date(fixing.date) << " - this is already present.");
    }
}

void StoredLoader::insertDividend(const Dividend& dividend) {
    if (!dividends_.insert(dividend).second) {
        WLOG("Skipped dividend " << dividend.name << "@" << io::iso_date(dividend.exDate)
            << " - this is already present.");
    }
}

void StoredLoader::reset() {
    data_.clear();
    fixings_.clear();
    dividends_.clear();
    actualDate_ = Date();
}

set<Date> StoredLoader::asofDates() const {
    set<Date> result;
    for (const auto& [d, _] : data_)
        result.insert(d);
    return result;
}

template <class Archive> void serialize(Archive& ar, MarketDatumMap& md, const unsigned int) {

    vector<pair<Date, MarketDatum*>> mdv;
    if constexpr (Archive::is_saving::value) {
        // Writing to an archive.
        for (const auto& [date, data] : md)
            for (const auto& datum : data)
                mdv.emplace_back(date, datum.get());
        ar & mdv;
    } else {
        // Reading from an archive.
        ar & mdv;
        for (const auto& [date, datum] : mdv) {
            ext::shared_ptr<MarketDatum> mdp(datum);
            md[date].insert(mdp);
        }
    }
}

template <class Archive>
void StoredLoader::serialize(Archive& ar, const unsigned int version) {
    ar & boost::serialization::base_object<Loader>(*this);
    ar & data_;
    ar & fixings_;
    ar & dividends_;
}

template void StoredLoader::serialize(boost::archive::binary_oarchive& ar, const unsigned int version);
template void StoredLoader::serialize(boost::archive::binary_iarchive& ar, const unsigned int version);

} // namespace data
} // namespace ore

BOOST_CLASS_EXPORT_IMPLEMENT(ore::data::StoredLoader);
