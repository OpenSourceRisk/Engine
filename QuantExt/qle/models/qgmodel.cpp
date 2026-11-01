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

#include <qle/models/qgmodel.hpp>
#include <qle/processes/irqgstateprocess.hpp>

#include <ql/math/ode/adaptiverungekutta.hpp>

namespace {
static constexpr double tiny = 1E-8;
}

namespace QuantExt {

QGModel::QGModel(const QuantLib::ext::shared_ptr<IrQGParametrization>& parametrization, const Measure measure,
                 const Discretization discretization, const bool evaluateBankAccount, const Real tStepSize,
                 const Real odeEps, Real odeH1, Real odeHMin)
    : parametrization_(parametrization), measure_(measure), discretization_(discretization),
      evaluateBankAccount_(evaluateBankAccount), tStepSize_(tStepSize), odeEps_(odeEps), odeH1_(odeH1),
      odeHMin_(odeHMin) {

    QL_REQUIRE(parametrization_ != nullptr, "QGModel: parametrization is null");

    stateProcess_ =
        QuantLib::ext::make_shared<IrQGStateProcess>(parametrization_, measure_, discretization_, evaluateBankAccount_);

    arguments_.resize(parametrization_->numberOfParameters());
    for (Size i = 0; i < parametrization_->numberOfParameters(); ++i)
        arguments_[i] = parametrization_->parameter(i);

    registerWith(parametrization_->termStructure());

    indexOffset_.resize(parametrization_->n() + 1);
    {
        Size counter = 0;
        for (Size i = 0; i < indexOffset_.size(); ++i) {
            indexOffset_[i] = counter;
            counter += i + 1;
        }
    }

    numberOf2dIndices_ = (parametrization_->n() + 1) * (parametrization_->n() + 2) / 2;
    inverseIndices_.resize(numberOf2dIndices_);
    {
        Size counter = 0;
        for (Size i = 0; i < parametrization_->n() + 1; ++i) {
            for (Size j = 0; j <= i; ++j) {
                inverseIndices_[counter++] = std::make_pair(i, j);
            }
        }
    }

    initabc();
}

void QGModel::initabc() const {

    abcGrid_.clear();
    a_.clear();
    int_a_.clear();
    C_.clear();
    B_.clear();
    A_.clear();

    abcGrid_.push_back(0.0);
    a_.push_back(0.0);
    int_a_.push_back(0.0);
    C_.push_back(std::vector<std::vector<Real>>(1, std::vector<Real>(numberOf2dIndices_, 0.0)));
    B_.push_back(std::vector<std::vector<Real>>(1, std::vector<Real>(parametrization_->n() + 1, 0.0)));
    A_.push_back(std::vector<Real>(1, 0.0));
}

QuantLib::Real QGModel::discountBond(const QuantLib::Time t, const QuantLib::Time T, const QuantLib::Array& x,
                                     const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve) const {
    if (QuantLib::close_enough(t, T))
        return 1.0;
    QL_REQUIRE(T >= t && t >= 0.0, "T(" << T << ") >= t(" << t << ") >= 0 required in QGModel::discountBond");

    Array s(x.begin(), std::next(x.begin(), parametrization_->n() + 1));

    return (discountCurve.empty()
                ? parametrization_->termStructure()->discount(T) / parametrization_->termStructure()->discount(t)
                : discountCurve->discount(T) / discountCurve->discount(t)) *
           std::exp(DotProduct(s, C(t, T) * s) + DotProduct(B(t, T), s) + A(t, T));
}

Array QGModel::precomputeDiscountBondParameters(
    Time t, Time T, const Handle<YieldTermStructure>& discountCurve) const {
    const Size dimension = n();
    // Discount ratio, A, B, then C in row-major order.
    Array parameters(2 + dimension + dimension * dimension, 0.0);
    parameters[0] = 1.0;
    if (QuantLib::close_enough(t, T))
        return parameters;
    QL_REQUIRE(T >= t && t >= 0.0,
               "T(" << T << ") >= t(" << t << ") >= 0 required in QGModel::precomputeDiscountBondParameters");
    const auto& curve = discountCurve.empty() ? parametrization_->termStructure() : discountCurve;
    parameters[0] = curve->discount(T) / curve->discount(t);
    const Matrix c = C(t, T);
    const Array b = B(t, T);
    parameters[1] = A(t, T);
    for (Size i = 0; i < dimension; ++i) {
        parameters[2 + i] = b[i];
        for (Size j = 0; j < dimension; ++j)
            parameters[2 + dimension + i * dimension + j] = c(i, j);
    }
    return parameters;
}

Real QGModel::discountBond(const Array& parameters, const Array& x) const {
    const Size dimension = n();
    QL_REQUIRE(parameters.size() == 2 + dimension + dimension * dimension,
               "QGModel::discountBond(): expected " << 2 + dimension + dimension * dimension
                                                   << " precomputed parameters");
    QL_REQUIRE(x.size() >= dimension,
               "QGModel::discountBond(): expected a state of at least dimension " << dimension);
    Real quadratic = 0.0, linear = 0.0;
    for (Size i = 0; i < dimension; ++i) {
        Real row = 0.0;
        for (Size j = 0; j < dimension; ++j)
            row += parameters[2 + dimension + i * dimension + j] * x[j];
        quadratic += x[i] * row;
        linear += parameters[2 + i] * x[i];
    }
    return parameters[0] * std::exp(quadratic + linear + parameters[1]);
}

QuantLib::Real QGModel::numeraireRatio(const QuantLib::Time t, const QuantLib::Array& x,
                                       const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve) const {
    QL_REQUIRE(measure_ == IrModel::Measure::BA, "QGModel::numeraireRatio() supports BA measure only currently.");
    return std::exp(x[parametrization_->n() + 1] + integral_a(t)) /
           (discountCurve.empty() ? parametrization_->termStructure()->discount(t) : discountCurve->discount(t));
}

QuantLib::Real QGModel::shortRate(const QuantLib::Time t, const QuantLib::Array& x,
                                  const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve) const {

    return std::accumulate(x.begin(), std::next(x.begin(), n()), 0.0) + a(t) +
           (discountCurve.empty() ? parametrization_->termStructure()->forwardRate(t, t, Compounding::Continuous)
                                  : discountCurve->forwardRate(t, t, Compounding::Continuous));
}

Array QGModel::marginalStep(const Time t0, const Array& x0, const Time dt, const Array& dw) const {
    return stateProcess_->evolve(t0, x0, dt, dw);
}

void QGModel::generateArguments() {
    parametrization_->updateParametrization();
    initabc();
}

Size QGModel::n() const { return parametrization_->n() + 1; }
Size QGModel::m() const { return parametrization_->m() + 1; }
Size QGModel::n_aux() const { return evaluateBankAccount_ && measure_ == Measure::BA ? 1 : 0; }
Size QGModel::m_aux() const { return 0; }

void QGModel::calibrateVolatilitiesIterativeStatisticalWithRiskNeutralVolatility(
    const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, OptimizationMethod& method,
    const EndCriteria& endCriteria, const Constraint& constraint, const std::vector<Real>& weights) {
    for (Size i = 0; i < helpers.size(); ++i) {
        std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> h(1, helpers[i]);
        calibrate(h, method, endCriteria, constraint, weights, MoveVolatilityRaw(i));
    }
    update();
}

void QGModel::calibrateVolatilitiesGlobalStatisticalWithRiskNeutralVolatility(
    const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, OptimizationMethod& method,
    const EndCriteria& endCriteria, const Constraint& constraint, const std::vector<Real>& weights) {
    calibrate(helpers, method, endCriteria, constraint, weights, MoveVolatilityRaw(0, helpers.size()));
    update();
}

std::vector<bool> QGModel::MoveVolatilityRaw(const Size i) {
    QL_REQUIRE(i < parametrization_->parameter(0)->size(),
               "volatility index (" << i << ") out of range 0..." << parametrization_->parameter(0)->size() - 1);
    std::vector<bool> res(parametrization_->parameter(0)->size() + parametrization_->parameter(1)->size() +
                              parametrization_->parameter(2)->size() + parametrization_->parameter(3)->size() +
                              parametrization_->parameter(4)->size() + parametrization_->parameter(5)->size(),
                          true);
    res[i] = false;
    return res;
}

std::vector<bool> QGModel::MoveVolatilityRaw(const Size i, const Size j) {
    QL_REQUIRE(j <= parametrization_->parameter(0)->size(),
               "volatility index (" << j << ") out of range 0..." << parametrization_->parameter(0)->size());
    std::vector<bool> res(parametrization_->parameter(0)->size() + parametrization_->parameter(1)->size() +
                              parametrization_->parameter(2)->size() + parametrization_->parameter(3)->size() +
                              parametrization_->parameter(4)->size() + parametrization_->parameter(5)->size(),
                          true);
    for (Size k = i; k < j; ++k)
        res[k] = false;
    return res;
}

Matrix QGModel::C(const Real t, const Real T) const {
    Matrix res(parametrization_->n() + 1, parametrization()->n() + 1);
    for (Size i = 0; i < res.rows(); ++i)
        for (Size j = 0; j < res.columns(); ++j)
            res(i, j) = C(t, T, i, j);
    return res;
}

Array QGModel::B(const Real t, const Real T) const {
    Array res(parametrization_->n() + 1);
    for (Size i = 0; i < res.size(); ++i)
        res[i] = B(t, T, i);
    return res;
}

Real QGModel::C(const Real t, const Real T, const Size i, const Size j) const {
    extendFunctions(T);
    return interpolate(C_, t, T, i, j);
}

Real QGModel::B(const Real t, const Real T, const Size i) const {
    extendFunctions(T);
    return interpolate(B_, t, T, i);
}

Real QGModel::A(const Real t, const Real T) const {
    extendFunctions(T);
    return interpolate(A_, t, T);
}

Real QGModel::a(const Real t) const {
    extendFunctions(t);
    return interpolate(a_, t);
}

Real QGModel::integral_a(const Real t) const {
    extendFunctions(t);
    int ind = std::max(
        0,
        static_cast<int>(std::distance(abcGrid_.begin(), std::upper_bound(abcGrid_.begin(), abcGrid_.end(), t))) - 1);
    int indp = std::min<int>(ind + 1, a_.size() - 1);
    return int_a_[ind] + 0.5 * (a_[ind] + a_[indp]) * (t - abcGrid_[ind]);
}

Size QGModel::index(const Size i, const Size j) const {
    if (j == Null<Size>())
        return i;
    return j <= i ? indexOffset_[i] + j : indexOffset_[j] + i;
}

std::tuple<Size, Size, Real> QGModel::getInterpolationWeights(const Real t) const {
    if (abcGrid_.size() == 1)
        return std::make_tuple(Size(0), Size(0), 1.0);
    Size ind = std::distance(abcGrid_.begin(), std::upper_bound(abcGrid_.begin(), abcGrid_.end(), t));
    if (ind == abcGrid_.size())
        return std::make_tuple(ind - 2, ind - 1, 0.0);
    if (ind == 0)
        return std::make_tuple(0, 1, 1.0);
    return std::make_tuple(ind - 1, ind, (abcGrid_[ind] - t) / (abcGrid_[ind] - abcGrid_[ind - 1]));
}

Real QGModel::interpolate(const std::vector<std::vector<std::vector<Real>>>& v, const Real t, const Real T,
                          const Size i, const Size j) const {
    if (T < tiny)
        return 0.0;
    auto [ind11, ind12, alpha1] = getInterpolationWeights(t);
    auto [ind21, ind22, alpha2] = getInterpolationWeights(T);
    return alpha1 * (alpha2 * v[ind21][ind11][index(i, j)] + (1.0 - alpha2) * v[ind22][ind11][index(i, j)]) +
           (1.0 - alpha1) * (alpha2 * v[ind21][std::min(ind12,ind21)][index(i, j)] + (1.0 - alpha2) * v[ind22][ind12][index(i, j)]);
}

Real QGModel::interpolate(const std::vector<std::vector<Real>>& v, const Real t, const Real T) const {
    auto [ind11, ind12, alpha1] = getInterpolationWeights(t);
    auto [ind21, ind22, alpha2] = getInterpolationWeights(T);
    return alpha1 * (alpha2 * v[ind21][ind11] + (1.0 - alpha2) * v[ind22][ind11]) +
           (1.0 - alpha1) * (alpha2 * v[ind21][std::min(ind12,ind21)] + (1.0 - alpha2) * v[ind22][ind12]);
}

Real QGModel::interpolate(const std::vector<Real>& v, const Real t) const {
    auto [ind1, ind2, alpha] = getInterpolationWeights(t);
    QL_REQUIRE(v.size() > ind2, "inerpolate3(" << t << "): internal error: " << ind2);
    return alpha * v[ind1] + (1.0 - alpha) * v[ind2];
}

void QGModel::extendFunctions(const Real T) const {

    Size originalSize = abcGrid_.size();

    while (T > abcGrid_.back() + tiny) {
        abcGrid_.push_back(abcGrid_.back() + tStepSize_);
    }

    if (abcGrid_.size() == originalSize)
        return;

    // std::cout << "******************* extend function T = " << T << std::endl;
    // std::cout << "extending from size " << originalSize << " to " << abcGrid_.size() << ", last time in grid is " << abcGrid_.back() << std::endl;

    // extend containers

    for (Size k = originalSize; k < abcGrid_.size(); ++k) {
        C_.push_back(std::vector<std::vector<Real>>(k + 1, std::vector<Real>(numberOf2dIndices_, 0.0)));
        B_.push_back(std::vector<std::vector<Real>>(k + 1, std::vector<Real>(parametrization_->n() + 1, 0.0)));
        A_.push_back(std::vector<Real>(k + 1, 0.0));
    }

    // std::cout << "TIdx,T,Csize,Bsize,Asize" << std::endl;
    // for(Size i=0;i<abcGrid_.size();++i) {
    //     std::cout << i << "," << abcGrid_[i] << "," << C_[i].size() << "," << B_[i].size() << "," << A_[i].size() << std::endl;
    // }

    a_.resize(abcGrid_.size());
    int_a_.resize(abcGrid_.size(), 0.0);

    // loop over newly added T > 0 and populate C, B, A, a

    QuantLib::AdaptiveRungeKutta<Real> rungeKutta(odeEps_, odeH1_, odeHMin_);

    for (Size l = abcGrid_.size() - 1; l >= originalSize; --l) {

        Real T = abcGrid_[l];

        // std::cout << "determine C,B,A,a for T = " << T << std::endl;

        // integrate ODE for C, B

        auto odeFctBC = [this, &T](const Real tau, const std::vector<Real>& y) {

            Real t = T - tau;
            std::vector<Real> result(numberOf2dIndices_ + parametrization_->n() + 1);

            auto sigma = parametrization_->sigma(t);
            auto kappa = parametrization_->kappa(t);
            auto gamma = parametrization_->gamma(t);
            auto Sigma = transpose(sigma) * sigma;

            for (Size k = 0; k < numberOf2dIndices_; ++k) {
                auto [i, j] = inverseIndices_[k];
                Real sum = 0.0;
                for (Size a = 0; a < parametrization_->n() + 1; ++a) {
                    for (Size b = 0; b < a; ++b) {
                        sum += 2.0 * Sigma(a, b) * y[index(a, i)] * y[index(b, j)];
                    }
                    sum += Sigma(a, a) * y[index(a, i)] * y[index(a, j)];
                }
                result[k] = -(kappa[i] + kappa[j]) * y[k] + 2.0 * sum - gamma(i, j);
            }

            for (Size i = 0; i < parametrization_->n() + 1; ++i) {
                Real sum = 0.0;
                for (Size a = 0; a < parametrization_->n() + 1; ++a) {
                    for (Size b = 0; b < a; ++b) {
                        sum += 4.0 * Sigma(a, b) * y[numberOf2dIndices_ + a] * y[index(b, i)];
                    }
                    sum += 2.0 * Sigma(a, a) * y[numberOf2dIndices_ + a] * y[index(a, i)];
                }
                result[numberOf2dIndices_ + i] =
                    -kappa[i] * y[numberOf2dIndices_ + i] + sum - (i == parametrization_->n() ? 0.0 : 1.0);
            }

            return result;
        };

        std::vector<Real> startValue(numberOf2dIndices_ + parametrization_->n() + 1, 0.0);

        Real startTau = 0.0;
        for (int k = l - 1; k >= 0; --k) {
            Real t = abcGrid_[k];
            startValue = rungeKutta(odeFctBC, startValue, startTau, T - t);
            startTau = T - t;
            for (Size m = 0; m < numberOf2dIndices_; ++m) {
                C_[l][k][m] = startValue[m];
            }
            for (Size m = 0; m < parametrization_->n() + 1; ++m) {
                B_[l][k][m] = startValue[numberOf2dIndices_ + m];
            }
        }

        // std::cout << "Tidx,T,tidx,t,m,C,B" << std::endl;
        // for (Size k = 0; k <= l; ++k) {
        //     for(Size m=0;m<numberOf2dIndices_;++m) {
        //         std::cout << l << "," << abcGrid_[l] << "," << k << "," << abcGrid_[k] << "," << m << "," << C_[l][k][m]
        //                   << "," << (m < parametrization_->n() + 1 ? B_[l][k][m] : 0.0) << std::endl;
        //     }
        // }
    }

    // std:: cout << "determine a" << std::endl;

    // determine a from B, C

    for (Size l = originalSize; l < abcGrid_.size(); ++l) {
        Real T0 = abcGrid_[l - 1];
        Real T = abcGrid_[l];
        for (Size m = 0; m < l; ++m) {
            Real t0 = abcGrid_[m];
            Real t1 = abcGrid_[m + 1];
            Real tmid = 0.5 * (t0 + t1);
            auto sigma = parametrization_->sigma(tmid);
            auto Sigma = transpose(sigma) * sigma;
            Real sum = 0.0;
            for (Size a = 0; a < parametrization_->n() + 1; ++a) {
                for (Size b = 0; b < a; ++b) {
                    sum += 2.0 * Sigma(a, b) * (C(tmid, T, a, b) + 0.5 * B(tmid, T, a) * B(tmid, T, b));
                }
                sum += Sigma(a, a) * (C(tmid, T, a, a) + 0.5 * B(tmid, T, a) * B(tmid, T, a));
            }
            int_a_[l] += (t1 - t0) * sum;
        }
        Real average_a = 1 / (T - T0) * (int_a_[l] - int_a_[l - 1]);
        a_[l] = a_[l - 1] + (average_a - a_[l - 1]) * 2.0;
    }

    // std::cout << "tIdx,t,a" << std::endl;
    // for(Size l=0;l<abcGrid_.size();++l) {
    //     std::cout << l << "," << abcGrid_[l] << "," << a_[l] << std::endl;
    // }

    // integrate ODE for A, using B, C, a

    // std::cout << "determine A" << std::endl;
    // std::cout << "TIdx,T,tIdx,t,a" << std::endl;

    for (Size l = abcGrid_.size() - 1; l > originalSize - 1; --l) {

        Real T = abcGrid_[l];

        auto odeFctA = [this, &T](const Real tau, const std::vector<Real>& y) {
            Real t = T - tau;
            std::vector<Real> result(1);

            auto sigma = parametrization_->sigma(t);
            auto kappa = parametrization_->kappa(t);
            auto gamma = parametrization_->gamma(t);
            auto Sigma = transpose(sigma) * sigma;

            Real sum = 0.0;
            for (Size a = 0; a < parametrization_->n() + 1; ++a) {
                for (Size b = 0; b < a; ++b) {
                    sum += 2.0 * Sigma(a, b) * (C(t, T, a, b) + 0.5 * B(t, T, a) * B(t, T, b));
                }
                sum += Sigma(a, a) * (C(t, T, a, a) + 0.5 * B(t, T, a) * B(t, T, a));
            }

            result[0] = -a(t) + sum;
            return result;
        };

        std::vector<Real> startValue(1, 0.0);

        Real startTau = 0.0;
        for (int k = l - 1; k >= 0; --k) {
            Real t = abcGrid_[k];
            startValue = rungeKutta(odeFctA, startValue, startTau, T - t);
            startTau = T - t;
            A_[l][k] = startValue[0];
        }
    }

    // for(Size l = 0;l<abcGrid_.size();++l) {
    //     for(Size k=0;k<=l;++k) {
    //         std::cout << l << "," << abcGrid_[l] << "," << k << "," << abcGrid_[k] << "," << A_[l][k] << std::endl;
    //     }
    // }

    // std::cout << "******************* extend function done." << std::endl;

}

} // namespace QuantExt
