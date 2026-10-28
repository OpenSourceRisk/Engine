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

/*! \file ored/marketdata/compositeloader.hpp
    \brief Loader that is a composite of two loaders
    \ingroup marketdata
*/

#pragma once

#include <ored/marketdata/fixings.hpp>
#include <ored/marketdata/loader.hpp>

#include <qle/indexes/dividendmanager.hpp>

#include <ql/shared_ptr.hpp>
#include <ql/time/date.hpp>

#include <set>
#include <string>
#include <vector>

namespace ore {
namespace data {

class MarketDatum;
class Wildcard;

class CompositeLoader : public Loader {
public:
    using Loader::get;

    CompositeLoader(const QuantLib::ext::shared_ptr<Loader>& a, const QuantLib::ext::shared_ptr<Loader>& b);

    //! \name Loader interface
    //@{
    std::vector<QuantLib::ext::shared_ptr<MarketDatum>> loadQuotes(const QuantLib::Date& d) const override;

    QuantLib::ext::shared_ptr<MarketDatum> tryGet(const std::string& name, const QuantLib::Date& d) const override;

    std::set<QuantLib::ext::shared_ptr<MarketDatum>> get(const std::set<std::string>& names,
        const QuantLib::Date& asof) const override;

    std::set<QuantLib::ext::shared_ptr<MarketDatum>> get(const Wildcard& wildcard,
        const QuantLib::Date& asof) const override;

    bool has(const std::string& name, const QuantLib::Date& d) const override;

    std::set<QuantLib::Date> asofDates() const override;

    std::set<Fixing> loadFixings() const override;

    std::set<QuantExt::Dividend> loadDividends() const override;
    //@}

private:
    const QuantLib::ext::shared_ptr<Loader> a_, b_;
};

} // namespace data
} // namespace ore
