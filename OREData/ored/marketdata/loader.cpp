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

#include <ored/marketdata/loader.hpp>
#include <ored/marketdata/marketdatum.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/wildcard.hpp>

namespace ore {
namespace data {

using QuantExt::Dividend;
using namespace QuantLib;
using std::pair;
using std::set;
using std::string;

ext::shared_ptr<MarketDatum> Loader::get(const string& name, const Date& d) const {
    auto md = tryGet(name, d);
    QL_REQUIRE(md, "No MarketDatum for name " << name << " and date " << d);
    return md;
}

ext::shared_ptr<MarketDatum> Loader::tryGet(const string& name, const Date& d) const {
    for (const auto& md : loadQuotes(d)) {
        if (md->name() == name)
            return md;
    }
    return nullptr;
}

set<ext::shared_ptr<MarketDatum>> Loader::get(const set<string>& names, const Date& asof) const {
    set<ext::shared_ptr<MarketDatum>> result;
    for (const auto& md : loadQuotes(asof)) {
        if (names.contains(md->name()))
            result.insert(md);
    }
    return result;
}

set<ext::shared_ptr<MarketDatum>> Loader::get(const Wildcard& wildcard, const Date& asof) const {
    set<ext::shared_ptr<MarketDatum>> result;
    for (const auto& md : loadQuotes(asof)) {
        if (wildcard.matches(md->name()))
            result.insert(md);
    }
    return result;
}

bool Loader::has(const string& name, const Date& d) const {
    return tryGet(name, d) != nullptr;
}

bool Loader::hasQuotes(const Date& d) const {
    return !loadQuotes(d).empty();
}

ext::shared_ptr<MarketDatum> Loader::get(const pair<string, bool>& name, const Date& d) const {

    const auto& [mdName, mdOptional] = name;

    auto md = tryGet(mdName, d);
    if (md)
        return md;

    const Date& originalDate = actualDate() == Null<Date>() ? d : actualDate();
    if (mdOptional) {
        DLOG("Could not find quote for ID " << mdName << " with as of date " << io::iso_date(originalDate) << ".");
        return ext::shared_ptr<MarketDatum>();
    }

    QL_FAIL("Could not find quote for mandatory ID " << mdName << " with as of date " << io::iso_date(originalDate));
}

pair<bool, string> Loader::checkFxDuplicate(const ext::shared_ptr<MarketDatum>& md, const Date& d) const {

    auto fxQuote = ext::dynamic_pointer_cast<FXSpotQuote>(md);
    QL_REQUIRE(fxQuote, "checkFxDuplicate: expected an FXSpotQuote for " << md->name());
    const auto& cc1 = fxQuote->unitCcy();
    const auto& cc2 = fxQuote->ccy();
    string reverseName = "FX/RATE/" + cc2 + "/" + cc1;

    if (has(reverseName, d)) {
        if (fxDominance(cc1, cc2) == cc1 + cc2)
            return {true, reverseName};
        return {false, ""};
    }

    return {true, ""};
}

bool Loader::hasFixing(const string& name, const Date& d) const {
    return !getFixing(name, d).empty();
}

Fixing Loader::getFixing(const string& name, const Date& d) const {
    // We are returning the first fixing that matches the name and date.
    // If there are multiple fixings for the same name and date, this will return the first one found.
    for (const auto& fixing : loadFixings()) {
        if (fixing.name == name && fixing.date == d)
            return fixing;
    }
    return {};
}

set<Dividend> Loader::loadDividends() const { return {}; }

} // namespace data
} // namespace ore

BOOST_CLASS_EXPORT_IMPLEMENT(ore::data::Loader);
