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

#include <qle/math/gpuqrsolve.hpp>
#include <qle/math/randomvariable.hpp>
#include <qle/math/randomvariable_regressioncache.hpp>
#include <qle/math/randomvariablelsmbasissystem.hpp>

#include <ql/experimental/math/moorepenroseinverse.hpp>
#include <ql/math/comparison.hpp>
#include <ql/math/generallinearleastsquares.hpp>
#include <ql/math/matrixutilities/qrdecomposition.hpp>
#include <ql/math/matrixutilities/symmetricschurdecomposition.hpp>
#include <ql/math/rounding.hpp>

#include <boost/math/distributions/normal.hpp>

#include <boost/accumulators/accumulators.hpp>
#include <boost/accumulators/statistics/covariance.hpp>
#include <boost/accumulators/statistics/mean.hpp>
#include <boost/accumulators/statistics/stats.hpp>
#include <boost/accumulators/statistics/variance.hpp>
#include <boost/accumulators/statistics/variates/covariate.hpp>
#include <boost/archive/binary_iarchive.hpp>
#include <boost/archive/binary_oarchive.hpp>
#include <boost/functional/hash.hpp>

#include <map>

namespace QuantExt {

namespace {

double getDelta(const RandomVariable& x, const Real eps) {
    Real sum = 0.0;
    for (Size i = 0; i < x.size(); ++i) {
        sum += x[i] * x[i];
    }
    return std::sqrt(sum / static_cast<Real>(x.size())) * eps / 2.0;
}

} // namespace

Filter::~Filter() { clear(); }

Filter::Filter() : n_(0), constantData_(false), data_(nullptr), deterministic_(false) {}

Filter::Filter(const Filter& r) {
    n_ = r.n_;
    constantData_ = r.constantData_;
    if (r.data_) {
        data_ = new bool[n_];
        // std::memcpy(data_, r.data_, n_ * sizeof(bool));
        std::copy(r.data_, r.data_ + n_, data_);
    } else {
        data_ = nullptr;
    }
    deterministic_ = r.deterministic_;
}

Filter::Filter(Filter&& r) {
    n_ = r.n_;
    constantData_ = r.constantData_;
    data_ = r.data_;
    r.data_ = nullptr;
    deterministic_ = r.deterministic_;
}

Filter& Filter::operator=(const Filter& r) {
    if (r.deterministic_) {
        deterministic_ = true;
        if (data_) {
            delete[] data_;
            data_ = nullptr;
        }
    } else {
        if (r.n_ != 0) {
            if (n_ != r.n_ || deterministic_) {
                if (data_)
                    delete[] data_;
                data_ = new bool[r.n_];
            }
            // std::memcpy(data_, r.data_, r.n_ * sizeof(bool));
            std::copy(r.data_, r.data_ + r.n_, data_);
        } else {
            if (data_) {
                delete[] data_;
                data_ = nullptr;
            }
        }
        deterministic_ = false;
    }
    n_ = r.n_;
    constantData_ = r.constantData_;
    return *this;
}

Filter& Filter::operator=(Filter&& r) {
    n_ = r.n_;
    constantData_ = r.constantData_;
    if (data_) {
        delete[] data_;
    }
    data_ = r.data_;
    r.data_ = nullptr;
    deterministic_ = r.deterministic_;
    return *this;
}

Filter::Filter(const Size n, const bool value) : n_(n), constantData_(value), data_(nullptr), deterministic_(n != 0) {}

void Filter::clear() {
    n_ = 0;
    constantData_ = false;
    if (data_) {
        delete[] data_;
        data_ = nullptr;
    }
    deterministic_ = false;
}

void Filter::updateDeterministic() {
    if (deterministic_ || !initialised())
        return;
    for (Size i = 1; i < n_; ++i) {
        if (data_[i] != data_[0]) {
            return;
        }
    }
    setAll(data_[0]);
}

void Filter::setAll(const bool v) {
    QL_REQUIRE(n_ > 0, "Filter::setAll(): dimension is zero");
    if (data_) {
        delete[] data_;
        data_ = nullptr;
    }
    constantData_ = v;
    deterministic_ = true;
}

void Filter::resetSize(const Size n) {
    QL_REQUIRE(deterministic_, "Filter::resetSize(): only possible for deterministic variables.");
    n_ = n;
}

void Filter::expand() {
    if (!deterministic_)
        return;
    deterministic_ = false;
    data_ = new bool[n_];
    std::fill(data_, data_ + n_, constantData_);
}

bool operator==(const Filter& a, const Filter& b) {
    if (a.size() != b.size())
        return false;
    if (a.deterministic_ && b.deterministic_) {
        return a.constantData_ == b.constantData_;
    } else {
        for (Size j = 0; j < a.size(); ++j)
            if (a[j] != b[j]) {
                return false;
            }
    }
    return true;
}

bool operator!=(const Filter& a, const Filter& b) { return !(a == b); }

Filter operator&&(const Filter& x, const Filter& y) {
    return operator&&(Filter(x), y);
}

Filter operator&&(Filter&& r, const Filter& y) {
    Filter x = std::move(r);
    QL_REQUIRE(!x.initialised() || !y.initialised() || x.size() == y.size(),
               "RandomVariable: x && y: x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    if (x.deterministic() && !x.constantData_)
        return Filter(x.size(), false);
    if (y.deterministic() && !y.constantData_)
        return Filter(y.size(), false);
    if (!x.initialised() || !y.initialised())
        return Filter();
    if (!y.deterministic_)
        x.expand();
    if (x.deterministic_) {
        x.constantData_ = x.constantData_ && y.constantData_;
    } else {
        for (Size i = 0; i < x.size(); ++i) {
            x.data_[i] = x.data_[i] && y[i];
        }
    }
    return x;
}

Filter operator||(const Filter& x, const Filter& y) {
    return operator||(Filter(x), y);
}

Filter operator||(Filter&& r, const Filter& y) {
    Filter x = std::move(r);
    QL_REQUIRE(!x.initialised() || !y.initialised() || x.size() == y.size(),
               "RandomVariable: x || y: x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    if (x.deterministic() && x.constantData_)
        return Filter(x.size(), true);
    if (y.deterministic() && y.constantData_)
        return Filter(y.size(), true);
    if (!x.initialised() || !y.initialised())
        return Filter();
    if (!y.deterministic_)
        x.expand();
    if (x.deterministic_) {
        x.constantData_ = x.constantData_ || y.constantData_;
    } else {
        for (Size i = 0; i < x.size(); ++i) {
            x.data_[i] = x.data_[i] || y[i];
        }
    }
    return x;
}

Filter equal(const Filter& x, const Filter& y) {
    return equal(Filter(x), y);
}

Filter equal(Filter&& r, const Filter& y) {
    Filter x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return Filter();
    QL_REQUIRE(x.size() == y.size(),
               "RandomVariable: equal(x,y): x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    if (!y.deterministic_)
        x.expand();
    if (x.deterministic_) {
        x.constantData_ = x.constantData_ == y.constantData_;
    } else {
        for (Size i = 0; i < x.size(); ++i) {
            x.data_[i] = x.data_[i] == y[i];
        }
    }
    return x;
}

Filter operator!(const Filter& x) {
    return operator!(Filter(x));
}

Filter operator!(Filter&& r) {
    Filter x = std::move(r);
    if (x.deterministic_)
        x.constantData_ = !x.constantData_;
    else {
        for (Size i = 0; i < x.size(); ++i) {
            x.data_[i] = !x.data_[i];
        }
    }
    return x;
}

RandomVariable::~RandomVariable() { clear(); }

RandomVariable::RandomVariable()
    : n_(0), constantData_(0.0), data_(nullptr), deterministic_(false), time_(Null<Real>()) {}

RandomVariable::RandomVariable(const RandomVariable& r) {
    n_ = r.n_;
    constantData_ = r.constantData_;
    if (r.data_) {
        data_ = new double[n_];
        // std::memcpy(data_, r.data_, n_ * sizeof(double));
        std::copy(r.data_, r.data_ + n_, data_);
    } else {
        data_ = nullptr;
    }
    deterministic_ = r.deterministic_;
    time_ = r.time_;
}

RandomVariable::RandomVariable(RandomVariable&& r) {
    n_ = r.n_;
    constantData_ = r.constantData_;
    data_ = r.data_;
    r.data_ = nullptr;
    deterministic_ = r.deterministic_;
    time_ = r.time_;
}

RandomVariable& RandomVariable::operator=(const RandomVariable& r) {
    if (r.deterministic_) {
        if (data_) {
            delete[] data_;
            data_ = nullptr;
        }
        deterministic_ = true;
    } else {
        if (r.n_ != 0) {
            if (n_ != r.n_ || deterministic_) {
                if (data_)
                    delete[] data_;
                data_ = new double[r.n_];
            }
            // std::memcpy(data_, r.data_, r.n_ * sizeof(double));
            std::copy(r.data_, r.data_ + r.n_, data_);
        } else {
            if (data_) {
                delete[] data_;
                data_ = nullptr;
            }
        }
        deterministic_ = false;
    }
    n_ = r.n_;
    constantData_ = r.constantData_;
    time_ = r.time_;
    return *this;
}

RandomVariable& RandomVariable::operator=(RandomVariable&& r) {
    n_ = r.n_;
    constantData_ = r.constantData_;
    if (data_) {
        delete[] data_;
    }
    data_ = r.data_;
    r.data_ = nullptr;
    deterministic_ = r.deterministic_;
    time_ = r.time_;
    return *this;
}

RandomVariable::RandomVariable(const Size n, const Real value, const Real time)
    : n_(n), constantData_(value), data_(nullptr), deterministic_(n != 0), time_(time) {}

RandomVariable::RandomVariable(const Filter& f, const Real valueTrue, const Real valueFalse, const Real time) {
    if (!f.initialised()) {
        data_ = nullptr;
        clear();
        return;
    }
    n_ = f.size();
    if (f.deterministic()) {
        data_ = nullptr;
        setAll(f.at(0) ? valueTrue : valueFalse);
    } else {
        constantData_ = 0.0;
        deterministic_ = false;
        data_ = new double[n_];
        for (Size i = 0; i < n_; ++i)
            set(i, f[i] ? valueTrue : valueFalse);
    }
    time_ = time;
}

RandomVariable::RandomVariable(const Size n, const Real* const data, const Real time) {
    n_ = n;
    deterministic_ = false;
    time_ = time;
    if (n_ != 0) {
        data_ = new double[n_];
        // std::memcpy(data_, array.begin(), n_ * sizeof(double));
        std::copy(data, data + n_, data_);
    } else {
        data_ = nullptr;
    }
    constantData_ = 0.0;
}

RandomVariable::RandomVariable(const std::vector<Real>& data, const Real time)
    : RandomVariable(data.size(), &data[0], time) {}

RandomVariable::RandomVariable(const QuantLib::Array& data, const Real time)
    : RandomVariable(data.size(), data.begin(), time) {}

void RandomVariable::copyToMatrixCol(QuantLib::Matrix& m, const Size j) const {
    if (deterministic_)
        std::fill(m.column_begin(j), std::next(m.column_end(j), n_), constantData_);
    else if (n_ != 0) {
        std::copy(data_, data_ + n_, m.column_begin(j));
    }
}

RandomVariable::operator Array() const {
    Array array(n_);
    if (deterministic_)
        std::fill(array.begin(), array.end(), constantData_);
    else if (n_ != 0) {
        // std::memcpy(array.begin(), data_, n_ * sizeof(double));
        std::copy(data_, data_ + n_, array.begin());
    }
    return array;
}

RandomVariable::operator std::vector<double>() const {
    std::vector<double> v(n_);
    if (deterministic_)
        std::fill(v.begin(), v.end(), constantData_);
    else if (n_ != 0) {
        // std::memcpy(array.begin(), data_, n_ * sizeof(double));
        std::copy(data_, data_ + n_, v.begin());
    }
    return v;
}

void RandomVariable::clear() {
    n_ = 0;
    constantData_ = 0.0;
    if (data_) {
        delete[] data_;
        data_ = nullptr;
    }
    deterministic_ = false;
    time_ = Null<Real>();
}

void RandomVariable::updateDeterministic() {
    if (deterministic_ || !initialised())
        return;
    for (Size i = 1; i < n_; ++i) {
        if (!QuantLib::close_enough(data_[i], data_[0])) {
            return;
        }
    }
    setAll(data_[0]);
}

void RandomVariable::setAll(const Real v) {
    QL_REQUIRE(n_ > 0, "RandomVariable::setAll(): dimension is zero");
    if (data_) {
        delete[] data_;
        data_ = nullptr;
    }
    constantData_ = v;
    deterministic_ = true;
}

void RandomVariable::resetSize(const Size n) {
    QL_REQUIRE(deterministic_, "RandomVariable::resetSize(): only possible for deterministic variables.");
    n_ = n;
}

void RandomVariable::expand() {
    if (!deterministic_)
        return;
    deterministic_ = false;
    data_ = new double[n_];
    std::fill(data_, data_ + n_, constantData_);
}

bool RandomVariable::isfinite() const {
    if (deterministic_)
        return std::isfinite(constantData_);
    for (Size i = 0; i < n_; ++i) {
        if (!std::isfinite(data_[i])) {
            return false;
        }
    }
    return true;
}

void RandomVariable::checkTimeConsistencyAndUpdate(const Real t) {
    QL_REQUIRE((time_ == Null<Real>() || t == Null<Real>()) || QuantLib::close_enough(time_, t),
               "RandomVariable: inconsistent times " << time_ << " and " << t);
    if (time_ == Null<Real>())
        time_ = t;
}

void checkTimeConsistency(const RandomVariable& x, const RandomVariable& y) {
    QL_REQUIRE((x.time() == Null<Real>() || y.time() == Null<Real>()) || QuantLib::close_enough(x.time(), y.time()),
               "got inconsistent random variable times (" << x.time() << ", " << y.time() << ")");
}

bool operator==(const RandomVariable& a, const RandomVariable& b) {
    if (a.size() != b.size())
        return false;
    if (a.deterministic_ && b.deterministic_) {
        return a.constantData_ == b.constantData_;
    } else {
        for (Size j = 0; j < a.size(); ++j)
            if (a[j] != b[j]) {
                return false;
            }
    }
    return QuantLib::close_enough(a.time(), b.time());
}

bool operator!=(const RandomVariable& a, const RandomVariable b) { return !(a == b); }

RandomVariable& RandomVariable::operator+=(const RandomVariable& y) {
    if (!y.initialised())
        clear();
    if (!initialised())
        return *this;
    QL_REQUIRE(size() == y.size(),
               "RandomVariable: x += y: x size (" << size() << ") must be equal to y size (" << y.size() << ")");
    checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        expand();
    else if (QuantLib::close_enough(y.constantData_, 0.0))
        return *this;
    if (deterministic_)
        constantData_ += y.constantData_;
    else {
        for (Size i = 0; i < n_; ++i) {
            data_[i] += y[i];
        }
    }
    return *this;
}

RandomVariable& RandomVariable::operator+=(const Real y) { return operator+=(RandomVariable(size(), y)); }

RandomVariable& RandomVariable::operator-=(const RandomVariable& y) {
    if (!y.initialised())
        clear();
    if (!initialised())
        return *this;
    QL_REQUIRE(size() == y.size(),
               "RandomVariable: x -= y: x size (" << size() << ") must be equal to y size (" << y.size() << ")");
    checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        expand();
    else if (QuantLib::close_enough(y.constantData_, 0.0))
        return *this;
    if (deterministic_)
        constantData_ -= y.constantData_;
    else {
        for (Size i = 0; i < n_; ++i) {
            data_[i] -= y[i];
        }
    }
    return *this;
}

RandomVariable& RandomVariable::operator-=(const Real y) { return operator-=(RandomVariable(size(), y)); }

RandomVariable& RandomVariable::operator*=(const RandomVariable& y) {
    if (!y.initialised())
        clear();
    if (!initialised())
        return *this;
    QL_REQUIRE(size() == y.size(),
               "RandomVariable: x *= y: x size (" << size() << ") must be equal to y size (" << y.size() << ")");
    checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        expand();
    else if (QuantLib::close_enough(y.constantData_, 1.0))
        return *this;
    if (deterministic_)
        constantData_ *= y.constantData_;
    else {
        for (Size i = 0; i < n_; ++i) {
            if (y[i] == 0.0 || data_[i] == 0.0)
                data_[i] = 0.0;
            else
                data_[i] *= y[i];
        }
    }
    return *this;
}

RandomVariable& RandomVariable::operator*=(const Real y) { return operator*=(RandomVariable(size(), y)); }

RandomVariable& RandomVariable::operator/=(const RandomVariable& y) {
    if (!y.initialised())
        clear();
    if (!initialised())
        return *this;
    QL_REQUIRE(size() == y.size(),
               "RandomVariable: x /= y: x size (" << size() << ") must be equal to y size (" << y.size() << ")");
    checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        expand();
    else if (QuantLib::close_enough(y.constantData_, 1.0))
        return *this;
    if (deterministic_)
        constantData_ /= y.constantData_;
    else {
        for (Size i = 0; i < n_; ++i) {
            data_[i] /= y[i];
        }
    }
    return *this;
}

RandomVariable& RandomVariable::operator/=(const Real y) { return operator/=(RandomVariable(size(), y)); }

RandomVariable operator+(const RandomVariable& x, const RandomVariable& y) {
    return operator+(RandomVariable(x), y);
}

RandomVariable operator+(RandomVariable&& r, const RandomVariable& y) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    x += y;
    return x;
}

RandomVariable operator+(Real y, const RandomVariable& x) {
    return operator+(y, RandomVariable(x));
}

RandomVariable operator+(Real y, RandomVariable&& r) {
    RandomVariable x = std::move(r);
    return std::move(x) + RandomVariable(x.size(), y);
}

RandomVariable operator+(const RandomVariable& x, Real y) {
    return operator+(RandomVariable(x), y);
}

RandomVariable operator+(RandomVariable&& r, Real y) {
    RandomVariable x = std::move(r);
    return std::move(x) + RandomVariable(x.size(), y);
}


RandomVariable operator-(const RandomVariable& x, const RandomVariable& y) {
    return operator-(RandomVariable(x), y);
}

RandomVariable operator-(RandomVariable&& r, const RandomVariable& y) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    x -= y;
    return x;
}

RandomVariable operator-(Real y, const RandomVariable& x) {
    return operator-(y, RandomVariable(x));
}

RandomVariable operator-(Real y, RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (!x.initialised())
        return RandomVariable();
    if (x.deterministic_)
        x.constantData_ = QuantLib::close_enough(x.constantData_, 0.0) ? y : y - x.constantData_;
    else {
        for (Size i = 0; i < x.size(); ++i)
            x.data_[i] = y - x.data_[i];
    }
    return x;
}

RandomVariable operator-(const RandomVariable& x, Real y) {
    return operator-(RandomVariable(x), y);
}

RandomVariable operator-(RandomVariable&& r, Real y) {
    RandomVariable x = std::move(r);
    return std::move(x) - RandomVariable(x.size(), y);
}


RandomVariable operator*(const RandomVariable& x, const RandomVariable& y) {
    return operator*(RandomVariable(x), y);
}

RandomVariable operator*(RandomVariable&& r, const RandomVariable& y) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    x *= y;
    return x;
}

RandomVariable operator*(Real y, const RandomVariable& x) {
    return operator*(y, RandomVariable(x));
}

RandomVariable operator*(Real y, RandomVariable&& r) {
    RandomVariable x = std::move(r);
    return std::move(x) * RandomVariable(x.size(), y);
}

RandomVariable operator*(const RandomVariable& x, Real y) {
    return operator*(RandomVariable(x), y);
}

RandomVariable operator*(RandomVariable&& r, Real y) {
    RandomVariable x = std::move(r);
    return std::move(x) * RandomVariable(x.size(), y);
}


RandomVariable operator/(const RandomVariable& x, const RandomVariable& y) {
    return operator/(RandomVariable(x), y);
}

RandomVariable operator/(RandomVariable&& r, const RandomVariable& y) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    x /= y;
    return x;
}

RandomVariable operator/(Real y, const RandomVariable& x) {
    return operator/(y, RandomVariable(x));
}

RandomVariable operator/(Real y, RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (!x.initialised())
        return RandomVariable();
    if (x.deterministic_)
        x.constantData_ = QuantLib::close_enough(x.constantData_, 1.0) ? y : y / x.constantData_;
    else {
        for (Size i = 0; i < x.size(); ++i)
            x.data_[i] = y / x.data_[i];
    }
    return x;
}

RandomVariable operator/(const RandomVariable& x, Real y) {
    return operator/(RandomVariable(x), y);
}

RandomVariable operator/(RandomVariable&& r, Real y) {
    RandomVariable x = std::move(r);
    return std::move(x) / RandomVariable(x.size(), y);
}


RandomVariable max(const RandomVariable& x, const RandomVariable& y) {
    return max(RandomVariable(x), y);
}

RandomVariable max(RandomVariable&& r, const RandomVariable& y) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    QL_REQUIRE(x.size() == y.size(),
               "RandomVariable: max(x,y): x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    x.checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        x.expand();
    if (x.deterministic())
        x.constantData_ = std::max(x.constantData_, y.constantData_);
    else {
        for (Size i = 0; i < x.size(); ++i) {
            x.data_[i] = std::max(x.data_[i], y[i]);
        }
    }
    return x;
}

RandomVariable max(const Real y, const RandomVariable& x) {
    return max(y, RandomVariable(x));
}

RandomVariable max(const Real y, RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (!x.initialised())
        return RandomVariable();
    if (x.deterministic_)
        x.constantData_ = std::max(y, x.constantData_);
    else {
        for (Size i = 0; i < x.size(); ++i)
            x.data_[i] = std::max(y, x.data_[i]);
    }
    return x;
}

RandomVariable max(const RandomVariable& x, const Real y) {
    return max(RandomVariable(x), y);
}

RandomVariable max(RandomVariable&& r, const Real y) {
    RandomVariable x = std::move(r);
    return max(y, std::move(x));
}


RandomVariable min(const RandomVariable& x, const RandomVariable& y) {
    return min(RandomVariable(x), y);
}

RandomVariable min(RandomVariable&& r, const RandomVariable& y) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    QL_REQUIRE(x.size() == y.size(),
               "RandomVariable: min(x,y): x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    x.checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        x.expand();
    if (x.deterministic())
        x.constantData_ = std::min(x.constantData_, y.constantData_);
    else {
        for (Size i = 0; i < x.size(); ++i) {
            x.data_[i] = std::min(x.data_[i], y[i]);
        }
    }
    return x;
}

RandomVariable min(const Real y, const RandomVariable& x) {
    return min(y, RandomVariable(x));
}

RandomVariable min(const Real y, RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (!x.initialised())
        return RandomVariable();
    if (x.deterministic_)
        x.constantData_ = std::min(y, x.constantData_);
    else {
        for (Size i = 0; i < x.size(); ++i)
            x.data_[i] = std::min(y, x.data_[i]);
    }
    return x;
}

RandomVariable min(const RandomVariable& x, const Real y) {
    return min(RandomVariable(x), y);
}

RandomVariable min(RandomVariable&& r, const Real y) {
    RandomVariable x = std::move(r);
    return min(y, std::move(x));
}


RandomVariable pow(const RandomVariable& x, const RandomVariable& y) {
    return pow(RandomVariable(x), y);
}

RandomVariable pow(RandomVariable&& r, const RandomVariable& y) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    QL_REQUIRE(x.size() == y.size(),
               "RandomVariable: pow(x,y): x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    x.checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        x.expand();
    else if (QuantLib::close_enough(y.constantData_, 1.0))
        return x;
    if (x.deterministic())
        x.constantData_ = std::pow(x.constantData_, y.constantData_);
    else {
        for (Size i = 0; i < x.size(); ++i) {
            x.data_[i] = std::pow(x.data_[i], y[i]);
        }
    }
    return x;
}

RandomVariable pow(const RandomVariable& x, const Real y) {
    return pow(RandomVariable(x), y);
}

RandomVariable pow(RandomVariable&& r, const Real y) {
    RandomVariable x = std::move(r);
    return pow(std::move(x), RandomVariable(x.size(), y));
}


RandomVariable round(const RandomVariable& x, const RandomVariable& y) {
    return round(RandomVariable(x), y);
}

RandomVariable round(RandomVariable&& r, const RandomVariable& y) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    QL_REQUIRE(x.size() == y.size(),
               "RandomVariable: round(x,y): x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    x.checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        x.expand();
    if (x.deterministic()) {
        QuantLib::Rounding rnd(y.constantData_, QuantLib::Rounding::Closest, 5);
        x.constantData_ = rnd(x.constantData_);
    } else {
        for (Size i = 0; i < x.size(); ++i) {
            QuantLib::Rounding rnd(y.constantData_, QuantLib::Rounding::Closest, 5);
            x.data_[i] = rnd(x.constantData_);
        }
    }
    return x;
}

RandomVariable round(const RandomVariable& x, const Real y) {
    return round(RandomVariable(x), y);
}

RandomVariable round(RandomVariable&& r, const Real y) {
    RandomVariable x = std::move(r);
    return round(std::move(x), RandomVariable(x.size(), y));
}


RandomVariable operator-(const RandomVariable& x) {
    return operator-(RandomVariable(x));
}

RandomVariable operator-(RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (x.deterministic_)
        x.constantData_ = -x.constantData_;
    else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = -x.data_[i];
        }
    }
    return x;
}

RandomVariable abs(const RandomVariable& x) {
    return abs(RandomVariable(x));
}

RandomVariable abs(RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (x.deterministic_)
        x.constantData_ = std::abs(x.constantData_);
    else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = std::abs(x.data_[i]);
        }
    }
    return x;
}

RandomVariable exp(const RandomVariable& x) {
    return exp(RandomVariable(x));
}

RandomVariable exp(RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (x.deterministic_)
        x.constantData_ = std::exp(x.constantData_);
    else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = std::exp(x.data_[i]);
        }
    }
    return x;
}

RandomVariable log(const RandomVariable& x) {
    return log(RandomVariable(x));
}

RandomVariable log(RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (x.deterministic_)
        x.constantData_ = std::log(x.constantData_);
    else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = std::log(x.data_[i]);
        }
    }
    return x;
}

RandomVariable sqrt(const RandomVariable& x) {
    return sqrt(RandomVariable(x));
}

RandomVariable sqrt(RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (x.deterministic_)
        x.constantData_ = std::sqrt(x.constantData_);
    else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = std::sqrt(x.data_[i]);
        }
    }
    return x;
}

RandomVariable frac(const RandomVariable& x) {
    return frac(RandomVariable(x));
}

RandomVariable frac(RandomVariable&& r) {
    RandomVariable x = std::move(r);
    double iptr;
    if (x.deterministic_)
        x.constantData_ = std::modf(x.constantData_, &iptr);
    else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = std::modf(x.data_[i], &iptr);
        }
    }
    return x;
}

RandomVariable sin(const RandomVariable& x) {
    return sin(RandomVariable(x));
}

RandomVariable sin(RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (x.deterministic_)
        x.constantData_ = std::sin(x.constantData_);
    else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = std::sin(x.data_[i]);
        }
    }
    return x;
}

RandomVariable cos(const RandomVariable& x) {
    return cos(RandomVariable(x));
}

RandomVariable cos(RandomVariable&& r) {
    RandomVariable x = std::move(r);
    if (x.deterministic_)
        x.constantData_ = std::cos(x.constantData_);
    else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = std::cos(x.data_[i]);
        }
    }
    return x;
}

RandomVariable normalCdf(const RandomVariable& x) {
    return normalCdf(RandomVariable(x));
}

RandomVariable normalCdf(RandomVariable&& r) {
    RandomVariable x = std::move(r);
    static const boost::math::normal_distribution<double> n;
    if (x.deterministic_)
        x.constantData_ = boost::math::cdf(n, x.constantData_);
    else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = boost::math::cdf(n, x.data_[i]);
        }
    }
    return x;
}

RandomVariable normalPdf(const RandomVariable& x) {
    return normalPdf(RandomVariable(x));
}

RandomVariable normalPdf(RandomVariable&& r) {
    RandomVariable x = std::move(r);
    static const boost::math::normal_distribution<double> n;
    if (x.deterministic_)
        x.constantData_ = boost::math::pdf(n, x.constantData_);
    else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = boost::math::pdf(n, x.data_[i]);
        }
    }
    return x;
}

Filter close_enough(const RandomVariable& x, const RandomVariable& y) {
    if (!x.initialised() || !y.initialised())
        return Filter();
    QL_REQUIRE(x.size() == y.size(), "RandomVariable: close_enough(x,y): x size ("
                                         << x.size() << ") must be equal to y size (" << y.size() << ")");
    checkTimeConsistency(x, y);
    if (x.deterministic_ && y.deterministic_) {
        return Filter(x.size(), QuantLib::close_enough(x.constantData_, y.constantData_));
    }
    Filter result(x.size(), false);
    for (Size i = 0; i < x.size(); ++i) {
        result.set(i, QuantLib::close_enough(x[i], y[i]));
    }
    return result;
}

bool close_enough_all(const RandomVariable& x, const RandomVariable& y) {
    QL_REQUIRE(x.size() == y.size(), "RandomVariable: close_enough_all(x,y): x size ("
                                         << x.size() << ") must be equal to y size (" << y.size() << ")");
    checkTimeConsistency(x, y);
    if (x.deterministic_ && y.deterministic_) {
        return QuantLib::close_enough(x.constantData_, y.constantData_);
    }
    for (Size i = 0; i < x.size(); ++i) {
        if (!QuantLib::close_enough(x[i], y[i]))
            return false;
    }
    return true;
}

RandomVariable conditionalResult(const Filter& f, const RandomVariable& x, const RandomVariable& y) {
    return conditionalResult(f, RandomVariable(x), y);
}

RandomVariable conditionalResult(const Filter& f, RandomVariable&& r, const RandomVariable& y) {
    RandomVariable x = std::move(r);
    if (!f.initialised() || !x.initialised() || !y.initialised())
        return RandomVariable();
    QL_REQUIRE(f.size() == x.size(),
               "conditionalResult(f,x,y): f size (" << f.size() << ") must match x size (" << x.size() << ")");
    QL_REQUIRE(f.size() == y.size(),
               "conditionalResult(f,x,y): f size (" << f.size() << ") must match y size (" << y.size() << ")");
    if (f.deterministic()) {
        if (f.at(0))
            return x;
        else {
            return y;
        }
    }
    x.checkTimeConsistencyAndUpdate(y.time());
    x.expand();
    for (Size i = 0; i < f.size(); ++i) {
        if (!f[i])
            x.set(i, y[i]);
    }
    return x;
}

RandomVariable indicatorEq(const RandomVariable& x, const RandomVariable& y, const Real trueVal, const Real falseVal) {
    return indicatorEq(RandomVariable(x), y, trueVal, falseVal);
}

RandomVariable indicatorEq(RandomVariable&& r, const RandomVariable& y, const Real trueVal, const Real falseVal) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    QL_REQUIRE(x.size() == y.size(), "RandomVariable: indicatorEq(x,y): x size ("
                                         << x.size() << ") must be equal to y size (" << y.size() << ")");
    x.checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        x.expand();
    if (x.deterministic()) {
        x.constantData_ = QuantLib::close_enough(x.constantData_, y.constantData_) ? trueVal : falseVal;
    } else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = QuantLib::close_enough(x.data_[i], y[i]) ? trueVal : falseVal;
        }
    }
    return x;
}

RandomVariable indicatorGt(const RandomVariable& x, const RandomVariable& y, const Real trueVal, const Real falseVal,
                           const Real eps) {
    return indicatorGt(RandomVariable(x), y, trueVal, falseVal, eps);
}

RandomVariable indicatorGt(RandomVariable&& r, const RandomVariable& y, const Real trueVal, const Real falseVal,
                           const Real eps) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    QL_REQUIRE(x.size() == y.size(), "RandomVariable: indicatorEq(x,y): x size ("
                                         << x.size() << ") must be equal to y size (" << y.size() << ")");
    x.checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        x.expand();
    if (eps != 0.0) {
        Real delta = getDelta(x - y, eps);
        if (!QuantLib::close_enough(delta, 0.0)) {
            // logistic function
            x.expand();
            Real delta = getDelta(x - y, eps);
            for (Size i = 0; i < x.n_; ++i) {
                x.data_[i] = falseVal + (trueVal - falseVal) * 1.0 / (1.0 + std::exp(-x.data_[i] / delta));
            }
            return x;
        }
    }
    // eps == 0.0 or delta == 0.0
    if (x.deterministic()) {
        x.constantData_ =
            (x.constantData_ > y.constantData_ && !QuantLib::close_enough(x.constantData_, y.constantData_)) ? trueVal
                                                                                                             : falseVal;
    } else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = (x.data_[i] > y[i] && !QuantLib::close_enough(x.data_[i], y[i])) ? trueVal : falseVal;
        }
    }
    return x;
}

RandomVariable indicatorGeq(const RandomVariable& x, const RandomVariable& y, const Real trueVal, const Real falseVal,
                            const Real eps) {
    return indicatorGeq(RandomVariable(x), y, trueVal, falseVal, eps);
}

RandomVariable indicatorGeq(RandomVariable&& r, const RandomVariable& y, const Real trueVal, const Real falseVal,
                            const Real eps) {
    RandomVariable x = std::move(r);
    if (!x.initialised() || !y.initialised())
        return RandomVariable();
    QL_REQUIRE(x.size() == y.size(), "RandomVariable: indicatorEq(x,y): x size ("
                                         << x.size() << ") must be equal to y size (" << y.size() << ")");
    x.checkTimeConsistencyAndUpdate(y.time());
    if (!y.deterministic_)
        x.expand();
    if (eps != 0.0) {
        Real delta = getDelta(x - y, eps);
        if (!QuantLib::close_enough(delta, 0.0)) {
            // logistic function
            x.expand();
            Real delta = getDelta(x - y, eps);
            for (Size i = 0; i < x.n_; ++i) {
                x.data_[i] = falseVal + (trueVal - falseVal) * 1.0 / (1.0 + std::exp(-x.data_[i] / delta));
            }
            return x;
        }
    }
    // eps == 0.0 or delta == 0.0
    if (x.deterministic()) {
        x.constantData_ =
            (x.constantData_ > y.constantData_ || QuantLib::close_enough(x.constantData_, y.constantData_)) ? trueVal
                                                                                                            : falseVal;
    } else {
        for (Size i = 0; i < x.n_; ++i) {
            x.data_[i] = (x.data_[i] > y[i] || QuantLib::close_enough(x.data_[i], y[i])) ? trueVal : falseVal;
        }
    }
    return x;
}

Filter operator<(const RandomVariable& x, const RandomVariable& y) {
    if (!x.initialised() || !y.initialised())
        return Filter();
    QL_REQUIRE(x.size() == y.size(),
               "RandomVariable: x < y: x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    checkTimeConsistency(x, y);
    if (x.deterministic_ && y.deterministic_) {
        return Filter(x.size(),
                      x.constantData_ < y.constantData_ && !QuantLib::close_enough(x.constantData_, y.constantData_));
    }
    Filter result(x.size(), false);
    for (Size i = 0; i < x.size(); ++i) {
        result.set(i, x[i] < y[i] && !QuantLib::close_enough(x[i], y[i]));
    }
    return result;
}

Filter operator<=(const RandomVariable& x, const RandomVariable& y) {
    if (!x.initialised() || !y.initialised())
        return Filter();
    QL_REQUIRE(x.size() == y.size(),
               "RandomVariable: x <= y: x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    checkTimeConsistency(x, y);
    if (x.deterministic_ && y.deterministic_) {
        return Filter(x.size(),
                      x.constantData_ < y.constantData_ || QuantLib::close_enough(x.constantData_, y.constantData_));
    }
    Filter result(x.size(), false);
    for (Size i = 0; i < x.size(); ++i) {
        result.set(i, x[i] < y[i] || QuantLib::close_enough(x[i], y[i]));
    }
    return result;
}

Filter operator>(const RandomVariable& x, const RandomVariable& y) {
    if (!x.initialised() || !y.initialised())
        return Filter();
    QL_REQUIRE(x.size() == y.size(),
               "RandomVariable: x > y: x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    checkTimeConsistency(x, y);
    if (x.deterministic_ && y.deterministic_) {
        return Filter(x.size(),
                      x.constantData_ > y.constantData_ && !QuantLib::close_enough(x.constantData_, y.constantData_));
    }
    Filter result(x.size(), false);
    for (Size i = 0; i < x.size(); ++i) {
        result.set(i, x[i] > y[i] && !QuantLib::close_enough(x[i], y[i]));
    }
    return result;
}

Filter operator>=(const RandomVariable& x, const RandomVariable& y) {
    if (!x.initialised() || !y.initialised())
        return Filter();
    QL_REQUIRE(x.size() == y.size(),
               "RandomVariable: x >= y: x size (" << x.size() << ") must be equal to y size (" << y.size() << ")");
    checkTimeConsistency(x, y);
    if (x.deterministic_ && y.deterministic_) {
        return Filter(x.size(),
                      x.constantData_ > y.constantData_ || QuantLib::close_enough(x.constantData_, y.constantData_));
    }
    Filter result(x.size(), false);
    for (Size i = 0; i < x.size(); ++i) {
        result.set(i, x[i] > y[i] || QuantLib::close_enough(x[i], y[i]));
    }
    return result;
}

RandomVariable applyFilter(const RandomVariable& x, const Filter& f, const bool compactify) {
    return applyFilter(RandomVariable(x), f, compactify);
}

RandomVariable applyFilter(RandomVariable&& r, const Filter& f, const bool compactify) {
    RandomVariable x = std::move(r);
    if (!x.initialised())
        return x;
    QL_REQUIRE(!f.initialised() || f.size() == x.size(), "RandomVariable: applyFitler(x,f): filter size ("
                                                             << f.size() << ") must be equal to x size (" << x.size()
                                                             << ")");
    if (!f.initialised())
        return x;
    if (f.deterministic()) {
        if (!f[0])
            return RandomVariable(compactify ? 0 : x.size(), 0.0, x.time());
        else
            return x;
    }

    if (compactify) {
        std::vector<double> tmp;
        for (Size i = 0; i < x.size(); ++i) {
            if (f[i])
                tmp.push_back(x[i]);
        }
        return RandomVariable(tmp.size(), tmp.empty() ? nullptr : &tmp[0], x.time());
    } else {
        if (x.deterministic_ && QuantLib::close_enough(x.constantData_, 0.0))
            return x;
        for (Size i = 0; i < x.size(); ++i) {
            if (!f[i])
                x.set(i, 0.0);
        }
        return x;
    }
}

RandomVariable applyInverseFilter(const RandomVariable& x, const Filter& f, const bool compactify) {
    return applyInverseFilter(RandomVariable(x), f, compactify);
}

RandomVariable applyInverseFilter(RandomVariable&& r, const Filter& f, const bool compactify) {
    RandomVariable x = std::move(r);
    if (!x.initialised())
        return x;
    QL_REQUIRE(!f.initialised() || f.size() == x.size(), "RandomVariable: applyFitler(x,f): filter size ("
                                                             << f.size() << ") must be equal to x size (" << x.size()
                                                             << ")");
    if (!f.initialised())
        return x;
    if (f.deterministic()) {
        if (f[0])
            return RandomVariable(x.size(), 0.0, x.time());
        else
            return x;
    }

    if (compactify) {
        std::vector<double> tmp;
        for (Size i = 0; i < x.size(); ++i) {
            if (!f[i])
                tmp.push_back(x[i]);
        }
        return RandomVariable(tmp.size(), tmp.empty() ? nullptr : &tmp[0], x.time());
    } else {
        if (x.deterministic_ && QuantLib::close_enough(x.constantData_, 0.0))
            return x;
        for (Size i = 0; i < x.size(); ++i) {
            if (f[i])
                x.set(i, 0.0);
        }
        return x;
    }
}

Matrix pcaCoordinateTransform(const std::vector<const RandomVariable*>& regressor, const Real varianceCutoff) {
    if (regressor.empty())
        return {};

    Matrix cov(regressor.size(), regressor.size());
    for (Size i = 0; i < regressor.size(); ++i) {
        cov(i, i) = variance(*regressor[i]).at(0);
        for (Size j = 0; j < i; ++j) {
            cov(i, j) = cov(j, i) = covariance(*regressor[i], *regressor[j]).at(0);
        }
    }

    QuantLib::SymmetricSchurDecomposition schur(cov);
    Real totalVariance = std::accumulate(schur.eigenvalues().begin(), schur.eigenvalues().end(), 0.0);

    Size keep = 0;
    Real explainedVariance = 0.0;
    while (keep < schur.eigenvalues().size() && explainedVariance < totalVariance * (1.0 - varianceCutoff)) {
        explainedVariance += schur.eigenvalues()[keep++];
    }

    Matrix result(keep, regressor.size());
    for (Size i = 0; i < keep; ++i) {
        std::copy(schur.eigenvectors().column_begin(i), schur.eigenvectors().column_end(i), result.row_begin(i));
    }
    return result;
}

std::vector<RandomVariable> applyCoordinateTransform(const std::vector<const RandomVariable*>& regressor,
                                                     const Matrix& transform) {
    QL_REQUIRE(transform.columns() == regressor.size(),
               "applyCoordinateTransform(): number of random variables ("
                   << regressor.size() << ") does not match number of columns in transform (" << transform.columns());
    if (regressor.empty())
        return {};
    Size n = regressor.front()->size();
    std::vector<RandomVariable> result(transform.rows(), RandomVariable(n, 0.0));
    for (Size i = 0; i < transform.rows(); ++i) {
        for (Size j = 0; j < transform.columns(); ++j) {
            result[i] += RandomVariable(n, transform(i, j)) * (*regressor[j]);
        }
    }
    return result;
}

std::vector<const RandomVariable*> vec2vecptr(const std::vector<RandomVariable>& values) {
    std::vector<const RandomVariable*> result(values.size());
    std::transform(values.begin(), values.end(), result.begin(), [](const RandomVariable& v) { return &v; });
    return result;
}

namespace {
Matrix getA(const Size m,
            const std::vector<std::function<RandomVariable(const std::vector<const RandomVariable*>&)>>& basisFn,
            const std::vector<const RandomVariable*>& regressor, const Filter& filter,
            const RandomVariable& sqrtWeights) {
    Matrix A(m, basisFn.size());
    for (Size j = 0; j < basisFn.size(); ++j) {
        RandomVariable a = basisFn[j](regressor);
        if (sqrtWeights.initialised())
            a *= sqrtWeights;
        if (filter.initialised()) {
            a = applyFilter(a, filter, true);
        }
        if (a.deterministic())
            std::fill(A.column_begin(j), A.column_end(j), a[0]);
        else
            a.copyToMatrixCol(A, j);
    }
    return A;
}
} // namespace

Array regressionCoefficients(
    RandomVariable r, std::vector<const RandomVariable*> regressor,
    const std::vector<std::function<RandomVariable(const std::vector<const RandomVariable*>&)>>& basisFn,
    const Filter& filter, const RandomVariable& weights, const RandomVariableRegressionMethod regressionMethod,
    const std::string& debugLabel, RandomVariableRegressionCache* cache) {

    for (auto const reg : regressor) {
        QL_REQUIRE(reg->size() == r.size(),
                   "regressor size (" << reg->size() << ") must match regressand size (" << r.size() << ")");
    }

    QL_REQUIRE(!filter.initialised() || filter.size() == r.size(),
               "filter size (" << filter.size() << ") must match regressand size (" << r.size() << ")");

    QL_REQUIRE(r.size() >= basisFn.size(), "regressionCoefficients(): sample size ("
                                               << r.size() << ") must be geq basis fns size (" << basisFn.size()
                                               << ")");


    Array res;

    RandomVariable sqrtWeights = weights.initialised() ? sqrt(weights) : RandomVariable();
    if (sqrtWeights.initialised()) {
        r *= sqrtWeights;
    }

    if (filter.initialised()) {
        r = applyFilter(r, filter, true);
        if (r.size() == 0)
            return Array(basisFn.size(), 0.0);
    }

    Array b = static_cast<Array>(r);

    if (regressionMethod == RandomVariableRegressionMethod::QR && gpuQrSolveApplicable(r.size())) {

        // method is qr and we can apply gpu

        res = gpuQrSolve(getA(r.size(), basisFn, regressor, filter, sqrtWeights), b);

    } else {

        // non-gpu path, check whether we have cached data

        RandomVariableRegressionCache::Key cacheKey;
        RandomVariableRegressionCache::Data cachedData;

        if (cache) {
            cacheKey = RandomVariableRegressionCache::Key(regressor, basisFn, filter, sqrtWeights, regressionMethod);
            if (cache->has(cacheKey))
                cachedData = cache->get(cacheKey);
        }

        if (regressionMethod == RandomVariableRegressionMethod::NORMAL) {

            ext::shared_ptr<Matrix> ATA, q, R;
            ext::shared_ptr<std::vector<QuantLib::Size>> lipvt;

            Matrix A = getA(r.size(), basisFn, regressor, filter, sqrtWeights);
            Matrix AT = transpose(A);

            if (std::holds_alternative<std::monostate>(cachedData)) {
                ATA = ext::make_shared<Matrix>(basisFn.size(), basisFn.size());
                *ATA = AT * A;
                q = ext::make_shared<Matrix>();
                R = ext::make_shared<Matrix>();
                lipvt = ext::make_shared<std::vector<Size>>();
                *lipvt = qrDecomposition(*ATA, *q, *R);
                if (cache)
                    cache->add(cacheKey, RandomVariableRegressionCache::DataNormal{ATA, q, R, lipvt});
            } else {
                std::tie(ATA, q, R, lipvt) = std::get<RandomVariableRegressionCache::DataNormal>(cachedData);
            }

            Array c = AT * b;

            res = qrSolve(*lipvt, *q, *R, c);

        } else if (regressionMethod == RandomVariableRegressionMethod::QR) {

            ext::shared_ptr<Matrix> q, R;
            ext::shared_ptr<std::vector<QuantLib::Size>> lipvt;

            if (std::holds_alternative<std::monostate>(cachedData)) {
                q = ext::make_shared<Matrix>();
                R = ext::make_shared<Matrix>();
                lipvt = ext::make_shared<std::vector<Size>>();
                *lipvt = qrDecomposition(getA(r.size(), basisFn, regressor, filter, sqrtWeights), *q, *R);
                if (cache)
                    cache->add(cacheKey, RandomVariableRegressionCache::DataQR{q, R, lipvt});
            } else {
                std::tie(q, R, lipvt) = std::get<RandomVariableRegressionCache::DataQR>(cachedData);
            }

            res = qrSolve(*lipvt, *q, *R, b);

        } else if (regressionMethod == RandomVariableRegressionMethod::SVD) {

            ext::shared_ptr<QuantLib::SVD> svd;

            if (std::holds_alternative<std::monostate>(cachedData)) {
                svd = ext::make_shared<SVD>(getA(r.size(), basisFn, regressor, filter, sqrtWeights));
                if (cache)
                    cache->add(cacheKey, RandomVariableRegressionCache::DataSVD{svd});
            } else {
                svd = std::get<RandomVariableRegressionCache::DataSVD>(cachedData);
            }

            const Matrix& V = svd->V();
            const Matrix& U = svd->U();
            const Array& w = svd->singularValues();
            Real threshold = r.size() * QL_EPSILON * w[0];
            res = Array(basisFn.size(), 0.0);
            for (Size i = 0; i < basisFn.size(); ++i) {
                if (w[i] > threshold) {
                    Real u = std::inner_product(U.column_begin(i), U.column_end(i), b.begin(), Real(0.0)) / w[i];
                    for (Size j = 0; j < basisFn.size(); ++j) {
                        res[j] += u * V[j][i];
                    }
                }
            }
        } else {
            QL_FAIL("regressionCoefficients(): unknown regression method, expected SVD, QR, NORMAL");
        }

    } // else (non-gpu path)

    if (!debugLabel.empty()) {
        RandomVariable y(r.size(), 0.0);
        for (Size i = 0; i < res.size(); ++i)
            y += RandomVariable(r.size(), res[i]) * basisFn[i](regressor);
        for (Size i = 0; i < r.size(); ++i) {
            std::cout << debugLabel << "," << r[i] << "," << y[i] << ",";
            for (Size j = 0; j < regressor.size(); ++j) {
                std::cout << regressor[j]->operator[](i) << (j == regressor.size() - 1 ? "\n" : ",");
            }
        }
        std::cout << std::flush;
    }

    // rough estimate, SVD is O(mn min(m,n))
    return res;
}

RandomVariable conditionalExpectation(
    const std::vector<const RandomVariable*>& regressor,
    const std::vector<std::function<RandomVariable(const std::vector<const RandomVariable*>&)>>& basisFn,
    const Array& coefficients) {
    QL_REQUIRE(!regressor.empty(), "regressor vector is empty");
    Size n = regressor.front()->size();
    for (Size i = 1; i < regressor.size(); ++i) {
        QL_REQUIRE(regressor[i] != nullptr, "regressor #" << i << " is null.");
        QL_REQUIRE(n == regressor[i]->size(), "regressor #" << i << " size (" << regressor[i]->size()
                                                            << ") must match regressor #0 size (" << n << ")");
    }
    QL_REQUIRE(basisFn.size() == coefficients.size(),
               "basisFn size (" << basisFn.size() << ") must match coefficients size (" << coefficients.size() << ")");
    RandomVariable r(n, 0.0);
    for (Size i = 0; i < coefficients.size(); ++i) {
        r = r + RandomVariable(n, coefficients[i]) * basisFn[i](regressor);
    }
    return r;
}

RandomVariable conditionalExpectation(
    const RandomVariable& r, const std::vector<const RandomVariable*>& regressor,
    const std::vector<std::function<RandomVariable(const std::vector<const RandomVariable*>&)>>& basisFn,
    const Filter& filter, const RandomVariable& weights, const RandomVariableRegressionMethod regressionMethod,
    const std::vector<const RandomVariable*>& finalRegressor, RandomVariableRegressionCache* cache) {
    if (r.deterministic())
        return r;
    auto coeff = regressionCoefficients(r, regressor, basisFn, filter, weights, regressionMethod, std::string(), cache);
    return conditionalExpectation(finalRegressor.empty() ? regressor : finalRegressor, basisFn, coeff);
}

RandomVariable expectation(const RandomVariable& r) {
    if (r.deterministic())
        return r;
    boost::accumulators::accumulator_set<double, boost::accumulators::stats<boost::accumulators::tag::mean>> acc;
    for (Size i = 0; i < r.size(); ++i)
        acc(r[i]);
    return RandomVariable(r.size(), boost::accumulators::mean(acc));
}

RandomVariable variance(const RandomVariable& r) {
    if (r.deterministic())
        return RandomVariable(r.size(), 0.0);
    boost::accumulators::accumulator_set<double, boost::accumulators::stats<boost::accumulators::tag::variance>> acc;
    for (Size i = 0; i < r.size(); ++i) {
        acc(r[i]);
    }
    return RandomVariable(r.size(), boost::accumulators::variance(acc));
}

RandomVariable covariance(const RandomVariable& r, const RandomVariable& s) {
    QL_REQUIRE(r.size() == s.size(), "covariance(RandomVariable r, RandomVariable s): inconsistent sizes r ("
                                         << r.size() << "), s(" << s.size() << ")");
    if (r.deterministic() || s.deterministic())
        return RandomVariable(r.size(), 0.0);
    boost::accumulators::accumulator_set<
        double,
        boost::accumulators::stats<boost::accumulators::tag::covariance<double, boost::accumulators::tag::covariate1>>>
        acc;
    for (Size i = 0; i < r.size(); ++i) {
        acc(r[i], boost::accumulators::covariate1 = s[i]);
    }
    return RandomVariable(r.size(), boost::accumulators::covariance(acc));
}

RandomVariable black(const RandomVariable& omega, const RandomVariable& t, const RandomVariable& strike,
                     const RandomVariable& forward, const RandomVariable& impliedVol) {
    Filter zeroStrike = close_enough(strike, RandomVariable(omega.size(), 0.0));
    Filter call = omega > RandomVariable(omega.size(), 0.0);
    RandomVariable stdDev = impliedVol * sqrt(t);
    RandomVariable d1 = log(forward / strike) / stdDev + RandomVariable(omega.size(), 0.5) * stdDev;
    RandomVariable d2 = d1 - stdDev;
    return applyFilter(forward, zeroStrike && call) +
           applyInverseFilter(omega * (forward * normalCdf(omega * d1) - strike * normalCdf(omega * d2)), zeroStrike);
}

RandomVariable indicatorDerivative(const RandomVariable& x, const double eps) {
    RandomVariable tmp(x.size(), 0.0);

    // We follow section 4, eq 10 in
    // Fries, 2017: Automatic Backward Differentiation for American Monte-Carlo Algorithms -
    //              ADD for Conditional Expectations and Indicator Functions


    Real delta = getDelta(x, eps);

    if (QuantLib::close_enough(delta, 0.0))
        return tmp;

    // compute derivative

    for (Size i = 0; i < tmp.size(); ++i) {

        // linear approximation of step
        // Real ax = std::abs(x[i]);
        // if (ax < delta) {
        //     tmp.set(i, 1.0 / (2.0 * delta));
        // }

        // logistic function
        // f(x)  = 1 / (1 + exp(-x / delta))
        // f'(x) = exp(-x/delta) / (delta * (1 + exp(-x / delta))^2)
        //       = 1.0 / (delta * ( 2 + exp(x / delta) + exp(-x / delta) )
        tmp.set(i, 1.0 / (delta * (2.0 + std::exp(1.0 / delta * x[i]) + std::exp(-1.0 / delta * x[i]))));
    }


    return tmp;
}

std::function<void(RandomVariable&)> RandomVariable::deleter =
    std::function<void(RandomVariable&)>([](RandomVariable& x) { x.clear(); });

std::vector<std::function<RandomVariable(const std::vector<const RandomVariable*>&)>>
multiPathBasisSystem(Size dim, Size order, QuantLib::LsmBasisSystem::PolynomialType type,
                     const std::set<std::set<Size>>& varGroups, Size basisSystemSizeBound) {

    thread_local static std::map<std::size_t,
                                 std::vector<std::function<RandomVariable(const std::vector<const RandomVariable*>&)>>>
        cache;

    QL_REQUIRE(order > 0, "multiPathBasisSystem: order must be > 0");
    if (basisSystemSizeBound != Null<Size>()) {
        while (RandomVariableLsmBasisSystem::size(dim, order, varGroups) > static_cast<Real>(basisSystemSizeBound) &&
               order > 1) {
            --order;
        }
    }

    std::size_t h = 0;
    boost::hash_combine(h, dim);
    boost::hash_combine(h, order);
    for (auto const& g : varGroups)
        for (auto const& v : g)
            boost::hash_combine(h, v);

    if (auto c = cache.find(h); c != cache.end())
        return c->second;
    auto tmp = RandomVariableLsmBasisSystem::multiPathBasisSystem(dim, order, type, varGroups);
    cache[h] = tmp;
    return tmp;
}

std::size_t hash_value(const RandomVariable& r) {
    std::size_t seed = r.size();
    if (!r.initialised()) {
        boost::hash_combine(seed, 42);
    } else {
        boost::hash_combine(seed, r.time());
        boost::hash_combine(seed, r[0]);
        if (!r.deterministic())
            boost::hash_range(seed, r.data(), r.data() + r.size());
    }
    return seed;
}

std::size_t hash_value(const Filter& r) {
    std::size_t seed = r.size();
    if (!r.initialised()) {
        boost::hash_combine(seed, 42);
    } else {
        boost::hash_combine(seed, r[0]);
        if (!r.deterministic())
            boost::hash_range(seed, r.data(), r.data() + r.size());
    }
    return seed;
}

template <class Archive> void Filter::serialize(Archive& ar, const unsigned int version) {
    ar & n_;
    ar & deterministic_;
    if (deterministic_) {
        if (Archive::is_loading::value)
            data_ = nullptr;
        ar & constantData_;
    } else if (n_ > 0) {
        if (Archive::is_loading::value)
            data_ = new bool[n_];
        auto tmpData = boost::serialization::make_array(data_, n_);
        ar & tmpData;
    }
}

template <class Archive> void RandomVariable::serialize(Archive& ar, const unsigned int version) {
    ar & n_;
    ar & deterministic_;
    ar & time_;
    if (deterministic_) {
        if (Archive::is_loading::value)
            data_ = nullptr;
        ar & constantData_;
    } else if (n_ > 0) {
        if (Archive::is_loading::value)
            data_ = new double[n_];
        auto tmpData = boost::serialization::make_array(data_, n_);
        ar & tmpData;
    }
}

template void Filter::serialize(boost::archive::binary_iarchive& ar, const unsigned int version);
template void Filter::serialize(boost::archive::binary_oarchive& ar, const unsigned int version);
template void RandomVariable::serialize(boost::archive::binary_iarchive& ar, const unsigned int version);
template void RandomVariable::serialize(boost::archive::binary_oarchive& ar, const unsigned int version);

} // namespace QuantExt

BOOST_CLASS_EXPORT_IMPLEMENT(QuantExt::Filter);
BOOST_CLASS_EXPORT_IMPLEMENT(QuantExt::RandomVariable);
