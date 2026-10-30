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

#include <qle/utilities/osutils.hpp>
#include <ored/utilities/currencyparser.hpp>
#include <ored/model/qgbuilder.hpp>
#include <ored/model/structuredmodelerror.hpp>
#include <ored/model/structuredmodelwarning.hpp>
#include <ored/model/utilities.hpp>
#include <ored/utilities/log.hpp>

#include <qle/models/qgconstantparametrization.hpp>
#include <qle/models/qgpiecewisestatisticalparametrization.hpp>
#include <qle/pricingengines/analyticqgswaptionengine.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

namespace ore {
namespace data {

QGBuilder::QGBuilder(const QuantLib::ext::shared_ptr<ore::data::Market>& market,
                     const QuantLib::ext::shared_ptr<QGModelData>& data, const IrModel::Measure measure,
                     const QGModel::Discretization discretization, const bool evaluateBankAccount,
                     const std::string& configuration, Real bootstrapTolerance, const bool continueOnError,
                     const std::string& referenceCalibrationGrid, const bool setCalibrationInfo, const std::string& id,
                     BlackCalibrationHelper::CalibrationErrorType calibrationErrorType,
                     const bool allowChangingFallbacksUnderScenarios, const bool allowModelFallbacks,
                     const bool dontCalibrate, const Real maxAtmStdDev)
    : IrModelBuilder(market, data, data->optionExpiries(), data->optionTerms(), data->optionStrikes(), configuration,
                     bootstrapTolerance, continueOnError, referenceCalibrationGrid, calibrationErrorType,
                     allowChangingFallbacksUnderScenarios, allowModelFallbacks,
                     (data->calibrateSigma() || data->calibrateKappa() || data->calibratePcaSigma0()) &&
                         data->calibrationType() != CalibrationType::None,
                     dontCalibrate, "QG", "QG", maxAtmStdDev),
      setCalibrationInfo_(setCalibrationInfo), measure_(measure), discretization_(discretization),
      evaluateBankAccount_(evaluateBankAccount), swaptionEngineMcSamples_(data->swaptionEngineMcSamples()) {}

QuantLib::Handle<QuantExt::QGModel> QGBuilder::modelAsQG() const {
    calculate();
    return modelQG_;
}

void QGBuilder::initParametrization() const {

    if (parametrizationInitializedOnAnchorDate_ == referenceDate_)
        return;

    auto qgData = QuantLib::ext::dynamic_pointer_cast<QGModelData>(data_);

    Currency ccy = parseCurrency(currency_);

    QL_REQUIRE(!qgData->calibrateSigma1(), "QGBuilder: calibration of sigma1 is not supported.");
    QL_REQUIRE(!qgData->calibrateKappa1(), "QGBuilder: calibration of kappa1 is not supported.");
    QL_REQUIRE(!qgData->calibrateEta(), "QGBuilder: calibration of eta is not supported.");
    QL_REQUIRE(!qgData->calibrateOmega(), "QGBuilder: calibration of omega is not supported.");

    std::vector<Matrix> sigma(qgData->sigmaValues().begin(), qgData->sigmaValues().end());
    std::vector<Array> kappa(qgData->kappaValues().begin(), qgData->kappaValues().end());
    std::vector<Real> sigma1(qgData->sigma1Values().begin(), qgData->sigma1Values().end());
    std::vector<Real> kappa1(qgData->kappa1Values().begin(), qgData->kappa1Values().end());
    std::vector<Real> eta(qgData->etaValues().begin(), qgData->etaValues().end());
    std::vector<Real> omega(qgData->omegaValues().begin(), qgData->omegaValues().end());

    if (qgData->calibrationType() == CalibrationType::StatisticalWithRiskNeutralVolatility) {

        DLOG("QGBuilder: building a QGPiecewiseStatisticalParametrization.");

        std::vector<QuantLib::Array> loadings;
        for (auto const& l : qgData->pcaLoadings()) {
            loadings.push_back(Array(l.begin(), l.end()));
        }

        Array times, values;

        if (qgData->calibratePcaSigma0()) {

            // if we calibrate, we overwrite the times with swaption times and use the front initial value as a guess

            QL_REQUIRE(!swaptionExpiries_.empty(), "QGBuilder:: no calibrating swaption provided.");
            QL_REQUIRE(!qgData->pcaSigma0Values().empty(),
                       "QGBuilder:: no initial value for PCASigma0 provided. At least one is required.");

            times = Array(swaptionExpiries_.begin(), std::next(swaptionExpiries_.end(), -1));
            values = Array(times.size() + 1, qgData->pcaSigma0Values().front());

        } else {

            // if we don't calibrate, we use the times and values from the parametrization

            times = Array(qgData->pcaSigma0Times().begin(), qgData->pcaSigma0Times().end());
            values = Array(qgData->pcaSigma0Values().begin(), qgData->pcaSigma0Values().end());
        }

        QL_REQUIRE(!sigma1.empty(), "QGBuilder: sigma1 empty");
        QL_REQUIRE(!kappa1.empty(), "QGBuilder: kappa1 empty");
        QL_REQUIRE(!eta.empty(), "QGBuilder: eta empty");
        QL_REQUIRE(!omega.empty(), "QGBuilder: omega empty");

        sigma1.resize(times.size() + 1, sigma1.back());
        kappa1.resize(times.size() + 1, kappa1.back());
        eta.resize(times.size() + 1, eta.back());
        omega.resize(times.size() + 1, omega.back());

        parametrization_ = QuantLib::ext::make_shared<IrQGPiecewiseStatisticalParametrization>(
            ccy, modelDiscountCurve_, times, values,
            Array(qgData->kappaValues().front().begin(), qgData->kappaValues().front().end()),
            Array(qgData->pcaSigmaRatios().begin(), qgData->pcaSigmaRatios().end()), loadings,
            Array(sigma1.begin(), sigma1.end()), Array(kappa1.begin(), kappa1.end()), Array(eta.begin(), eta.end()),
            Array(omega.begin(), omega.end()));

    } else {

        DLOG("QGBuilder: building a QGPiecewiseParametrization.");

        QL_REQUIRE(qgData->sigmaTimes() == qgData->kappaTimes() || qgData->kappaTimes().empty(),
                   "HwBuilder: sigma and kappa time grid must be identical or kappa must be constant");
        QL_REQUIRE(qgData->sigmaTimes() == qgData->sigma1Times() || qgData->sigma1Times().empty(),
                   "HwBuilder: sigma and sigma1 time grid must be identical or sigma1 must be constant");
        QL_REQUIRE(qgData->sigmaTimes() == qgData->kappa1Times() || qgData->kappa1Times().empty(),
                   "HwBuilder: sigma and kappa1 time grid must be identical or kappa1 must be constant");
        QL_REQUIRE(qgData->sigmaTimes() == qgData->etaTimes() || qgData->etaTimes().empty(),
                   "HwBuilder: sigma and eta time grid must be identical or eta must be constant");
        QL_REQUIRE(qgData->sigmaTimes() == qgData->omegaTimes() || qgData->omegaTimes().empty(),
                   "HwBuilder: sigma and omega time grid must be identical or omega must be constant");

        Array times(qgData->sigmaTimes().begin(), qgData->sigmaTimes().end());

        QL_REQUIRE(!sigma.empty(), "QGBuilder: sigma empty");
        QL_REQUIRE(!kappa.empty(), "QGBuilder: kappa empty");
        QL_REQUIRE(!sigma1.empty(), "QGBuilder: sigma1 empty");
        QL_REQUIRE(!kappa1.empty(), "QGBuilder: kappa1 empty");
        QL_REQUIRE(!eta.empty(), "QGBuilder: eta empty");
        QL_REQUIRE(!omega.empty(), "QGBuilder: omega empty");

        sigma.resize(times.size() + 1, sigma.back());
        kappa.resize(times.size() + 1, kappa.back());
        sigma1.resize(times.size() + 1, sigma1.back());
        kappa1.resize(times.size() + 1, kappa1.back());
        eta.resize(times.size() + 1, eta.back());
        omega.resize(times.size() + 1, omega.back());

        QL_REQUIRE(!qgData->calibrateSigma(), "QGBuilder: calibration of sigma is not supported.");
        QL_REQUIRE(!qgData->calibrateKappa(), "QGBuilder: calibration of kappa is not supported.");

        parametrization_ = QuantLib::ext::make_shared<QuantExt::IrQGPiecewiseParametrization>(
            ccy, modelDiscountCurve_, times, sigma, kappa, sigma1, kappa1, eta, omega);
    }

    auto m = QuantLib::ext::make_shared<QuantExt::QGModel>(
        QuantLib::ext::dynamic_pointer_cast<IrQGParametrization>(parametrization_), measure_, discretization_,
        evaluateBankAccount_, qgData->tStepSize(), qgData->odeEps(), qgData->odeH1(), qgData->odeHMin());
    model_.linkTo(m);
    modelQG_.linkTo(m);

    params_[referenceDate_] = model_->params();

    parametrizationInitializedOnAnchorDate_ = referenceDate_;

} // initiParametrization()

void QGBuilder::calibrate() const {

    auto qgData = QuantLib::ext::dynamic_pointer_cast<QGModelData>(data_);
    auto qgParametrization = QuantLib::ext::dynamic_pointer_cast<IrQGParametrization>(parametrization_);

    // call into the actual calibration routines
    QGCalibrationInfo calibrationInfo;
    error_ = QL_MAX_REAL;
    std::string errorTemplate =
        std::string("Failed to calibrate QG Model. ") +
        (continueOnError_ ? std::string("Calculation will proceed.") : std::string("Calculation will be aborted."));

    try {

        if (qgData->calibratePcaSigma0()) {

            auto timer = QuantExt::os::nanosecondsClock();

            // modelQG_->calibrateVolatilitiesIterativeStatisticalWithRiskNeutralVolatility(
            //     swaptionBasket_, *optimizationMethod_, endCriteria_);

            modelQG_->calibrateVolatilitiesGlobalStatisticalWithRiskNeutralVolatility(
                swaptionBasket_, *optimizationMethod_, endCriteria_);

            DLOG("QGBuilder: Calibration for qualifier " << qgData->qualifier() << " done in "
                                                         << (QuantExt::os::nanosecondsClock() - timer) / 1E6 << " ms. Calibration errors:");
            error_ = getCalibrationError(swaptionBasket_);
        }

    } catch (const std::exception& e) {
        // just log a warning, we check below if we meet the bootstrap tolerance and handle the result there
        StructuredModelErrorMessage(errorTemplate, e.what(), id_).log();
    }

    calibrationInfo.rmse = error_;
    if (fabs(error_) < bootstrapTolerance_) {
        // we check the log level here to avoid unnecessary computations
        if (Log::instance().filter(ORE_DEBUG) || setCalibrationInfo_) {
            DLOGGERSTREAM("Basket details:");
            try {
                auto d = getBasketDetails(calibrationInfo.swaptionData);
                DLOGGERSTREAM(d);
            } catch (const std::exception& e) {
                WLOG("An error occurred: " << e.what());
            }
            DLOGGERSTREAM("Calibration details (with time grid = calibration swaption expiries):");
            try {
                auto d = getCalibrationDetails(calibrationInfo, swaptionBasket_, qgParametrization);
                DLOGGERSTREAM(d);
            } catch (const std::exception& e) {
                WLOG("An error occurred: " << e.what());
            }
            DLOGGERSTREAM("Parameter details (with parameter time grid)");
            DLOGGERSTREAM(getCalibrationDetails(calibrationInfo, swaptionBasket_, qgParametrization))
            DLOGGERSTREAM("rmse = " << error_);
            calibrationInfo.valid = true;
        }
    } else {
        std::string exceptionMessage = "QG (" + qgData->qualifier() + ") calibration target function value (" +
                                       std::to_string(error_) + ") exceeds notification threshold (" +
                                       std::to_string(bootstrapTolerance_) + ").";
        StructuredModelWarningMessage(errorTemplate, exceptionMessage, id_).log();
        WLOGGERSTREAM("Basket details:");
        try {
            auto d = getBasketDetails(calibrationInfo.swaptionData);
            WLOGGERSTREAM(d);
        } catch (const std::exception& e) {
            WLOG("An error occurred: " << e.what());
        }
        WLOGGERSTREAM("Calibration details (with time grid = calibration swaption expiries):");
        try {
            auto d = getCalibrationDetails(calibrationInfo, swaptionBasket_, qgParametrization);
            WLOGGERSTREAM(d);
        } catch (const std::exception& e) {
            WLOG("An error occurred: " << e.what());
        }
        WLOGGERSTREAM("rmse = " << error_);
        calibrationInfo.valid = true;
        if (!continueOnError_) {
            QL_FAIL(exceptionMessage);
        }
    }

    modelQG_->setCalibrationInfo(calibrationInfo);

} // calibrate()

QuantLib::ext::shared_ptr<PricingEngine> QGBuilder::getPricingEngine() const {
    auto engine = QuantLib::ext::make_shared<QuantExt::AnalyticQGSwaptionEngine>(modelQG_, swaptionEngineMcSamples_,
                                                                                 calibrationDiscountCurve_);
    return engine;
}

} // namespace data
} // namespace ore
