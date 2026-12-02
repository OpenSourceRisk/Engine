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

#include <ored/marketdata/compositeloader.hpp>
#include <ored/marketdata/marketdatum.hpp>

namespace ore {
namespace data {

using namespace QuantLib;
using QuantExt::Dividend;
using std::set;
using std::string;
using std::vector;

CompositeLoader::CompositeLoader(const ext::shared_ptr<Loader>& a, const ext::shared_ptr<Loader>& b) : a_(a), b_(b) {
    QL_REQUIRE(a_ || b_, "CompositeLoader: at least one loader must not be null.");
}

vector<ext::shared_ptr<MarketDatum>> CompositeLoader::loadQuotes(const Date& d) const {

    // One of the loaders is null, so we can just return the results from the non-null loader.
    if (!b_)
        return a_->loadQuotes(d);
    if (!a_)
        return b_->loadQuotes(d);

    // Both loaders are non-null, so we need to combine the results.
    auto data = a_->loadQuotes(d);
    auto additionalData = b_->loadQuotes(d);
    data.insert(data.end(), additionalData.begin(), additionalData.end());
    return data;
}

ext::shared_ptr<MarketDatum> CompositeLoader::tryGet(const string& name, const Date& d) const {
    if (a_) {
        if (auto md = a_->tryGet(name, d))
            return md;
    }
    if (b_) {
        if (auto md = b_->tryGet(name, d))
            return md;
    }
    return nullptr;
}

set<ext::shared_ptr<MarketDatum>> CompositeLoader::get(const set<string>& names, const Date& asof) const {

    // One of the loaders is null, so we can just return the results from the non-null loader.
    if (!b_)
        return a_->get(names, asof);
    if (!a_)
        return b_->get(names, asof);

    // Both loaders are non-null, so we need to combine the results.
    auto result = a_->get(names, asof);
    auto additionalData = b_->get(names, asof);
    result.insert(additionalData.begin(), additionalData.end());
    return result;
}

set<ext::shared_ptr<MarketDatum>> CompositeLoader::get(const Wildcard& wildcard, const Date& asof) const {

    // One of the loaders is null, so we can just return the results from the non-null loader.
    if (!b_)
        return a_->get(wildcard, asof);
    if (!a_)
        return b_->get(wildcard, asof);

    // Both loaders are non-null, so we need to combine the results.
    auto result = a_->get(wildcard, asof);
    auto additionalData = b_->get(wildcard, asof);
    result.insert(additionalData.begin(), additionalData.end());
    return result;
}

bool CompositeLoader::has(const string& name, const Date& d) const {
    return (a_ && a_->has(name, d)) || (b_ && b_->has(name, d));
}

set<Date> CompositeLoader::asofDates() const {

    // One of the loaders is null, so we can just return the results from the non-null loader.
    if (!b_)
        return a_->asofDates();
    if (!a_)
        return b_->asofDates();

    // Both loaders are non-null, so we need to combine the results.
    auto result = a_->asofDates();
    auto additionalDates = b_->asofDates();
    result.insert(additionalDates.begin(), additionalDates.end());
    return result;
}

set<Fixing> CompositeLoader::loadFixings() const {

    // One of the loaders is null, so we can just return the results from the non-null loader.
    if (!b_)
        return a_->loadFixings();
    if (!a_)
        return b_->loadFixings();

    // Both loaders are non-null, so we need to combine the results.
    auto result = a_->loadFixings();
    auto additionalData = b_->loadFixings();
    result.insert(additionalData.begin(), additionalData.end());
    return result;
}

set<Dividend> CompositeLoader::loadDividends() const {

    // One of the loaders is null, so we can just return the results from the non-null loader.
    if (!b_)
        return a_->loadDividends();
    if (!a_)
        return b_->loadDividends();

    // Both loaders are non-null, so we need to combine the results.
    auto result = a_->loadDividends();
    auto additionalData = b_->loadDividends();
    result.insert(additionalData.begin(), additionalData.end());
    return result;
}

} // namespace data
} // namespace ore
