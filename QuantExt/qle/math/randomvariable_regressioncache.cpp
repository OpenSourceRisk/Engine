/*
 Copyright (C) 2026 AcadiaSoft, Inc.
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

#include <ql/math/matrixutilities/svd.hpp>

#include <qle/math/randomvariable_regressioncache.hpp>

#include <boost/container_hash/hash.hpp>

namespace QuantExt {

namespace {
template <class... Ts> struct overloaded : Ts... {
    using Ts::operator()...;
};

std::size_t size(const RandomVariableRegressionCache::Data& d) {
    return std::visit(
        overloaded{[](const std::monostate&) -> Size { return 0; },
                   [](const RandomVariableRegressionCache::DataQR& d) -> Size {
                       return 8 * (std::get<0>(d)->rows() * std::get<0>(d)->columns() +
                                   std::get<1>(d)->rows() * std::get<1>(d)->columns() + std::get<2>(d)->size());
                   },
                   [](const RandomVariableRegressionCache::DataSVD& d) -> Size {
                       return 8 * (d->U().rows() * d->U().columns() + d->V().rows() * d->V().columns());
                   },
                   [](const RandomVariableRegressionCache::DataNormal& d) -> Size {
                       return 8 * (std::get<0>(d)->rows() * std::get<0>(d)->columns() +
                                   std::get<1>(d)->rows() * std::get<1>(d)->columns() +
                                   std::get<2>(d)->rows() * std::get<2>(d)->columns() + std::get<3>(d)->size());
                   }},
        d);
}
} // namespace

RandomVariableRegressionCache::RandomVariableRegressionCache(const std::size_t maxSize) : maxSize_(maxSize) {}

RandomVariableRegressionCache::Key::Key(
    const std::vector<const RandomVariable*>& regressor,
    const std::vector<std::function<RandomVariable(const std::vector<const RandomVariable*>&)>>& basisFn,
    const Filter& filter, const RandomVariable& weights, const RandomVariableRegressionMethod regressionMethod) {
    value_ = 0;
    for (auto const& r : regressor)
        boost::hash_combine(value_, *r);
    boost::hash_combine(value_, filter);
    boost::hash_combine(value_, weights);
    boost::hash_combine(value_, static_cast<int>(regressionMethod));
    boost::hash_combine(value_, &basisFn);
}

std::size_t RandomVariableRegressionCache::Key::operator()() const { return value_; }

bool RandomVariableRegressionCache::has(const Key& key) const {
    if (auto it = data_.find(key()); it != data_.end()) {
        cacheHit_++;
        return true;
    }
    cacheMiss_++;
    return false;
}

RandomVariableRegressionCache::Data RandomVariableRegressionCache::get(const Key& key) const {
    if (auto it = data_.find(key()); it != data_.end()) {
        return it->second;
    }
    return {};
}

void RandomVariableRegressionCache::add(const RandomVariableRegressionCache::Key& key, Data d) {
    if (maxSize_ == 0)
        return;

    while (dataSize_ + QuantExt::size(d) > maxSize_ && !data_.empty()) {
        dataSize_ -= std::min(dataSize_, QuantExt::size(data_.begin()->second));
        data_.erase(data_.begin());
        cacheDelete_++;
    }

    dataSize_ += QuantExt::size(d);

    QL_REQUIRE(data_.insert(std::make_pair(key(), std::move(d))).second,
               "RandomVariableRegressionCache::addMatrixDecomposition(): called with key that is already present. This "
               "is unexpected.");
}

} // namespace QuantExt
