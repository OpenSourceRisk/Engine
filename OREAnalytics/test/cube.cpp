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

#include <filesystem>
#include <boost/test/unit_test.hpp>
#include <orea/cube/inmemorycashflowcube.hpp>
#include <orea/cube/inmemorycube.hpp>
#include <orea/cube/cube_io.hpp>
#include <orea/cube/npvcube.hpp>
#include <orea/cube/jaggedcube.hpp>
#include <orea/cube/jointcashflowcube.hpp>
#include <orea/engine/filteredsensitivitystream.hpp>
#include <orea/engine/observationmode.hpp>
#include <orea/engine/parametricvar.hpp>
#include <orea/engine/riskfilter.hpp>
#include <orea/engine/sensitivityaggregator.hpp>
#include <orea/engine/sensitivityanalysis.hpp>
#include <orea/engine/sensitivitycubestream.hpp>
#include <orea/engine/sensitivityfilestream.hpp>
#include <orea/engine/sensitivityinmemorystream.hpp>
#include <orea/engine/sensitivityrecord.hpp>
#include <orea/engine/sensitivitystream.hpp>
#include <orea/engine/stresstest.hpp>
#include <orea/engine/valuationcalculator.hpp>
#include <orea/engine/valuationengine.hpp>
#include <orea/scenario/crossassetmodelscenariogenerator.hpp>
#include <orea/scenario/scenariosimmarket.hpp>
#include <orea/scenario/scenariosimmarketparameters.hpp>
#include <orea/scenario/simplescenariofactory.hpp>
#include <ored/model/crossassetmodelbuilder.hpp>
#include <ored/model/lgmdata.hpp>
#include <ored/portfolio/builders/swap.hpp>
#include <ored/portfolio/portfolio.hpp>
#include <ored/portfolio/swap.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/fileio.hpp>
#include <ored/utilities/osutils.hpp>
#include <ql/math/randomnumbers/mt19937uniformrng.hpp>
#include <ql/time/calendars/target.hpp>
#include <ql/time/date.hpp>
#include <ql/time/daycounters/actualactual.hpp>
#include <ored/utilities/toplevelfixture.hpp>
#include <test/oreatoplevelfixture.hpp>
#include <ored/report/inmemoryreport.hpp>
#include <orea/app/reportwriter.hpp>

#include "testmarket.hpp"

using namespace ore::analytics;
using namespace boost::unit_test_framework;
using std::string;
using std::vector;

namespace {

struct FileCleanup {
    string filename;
    ~FileCleanup() { std::filesystem::remove(filename); }
};

void initCube(NPVCube& cube) {
    // Set every (i,j,k,d) node to be i*1000000 + j + (k/1000000) + d*3
    for (Size i = 0; i < cube.numIds(); ++i) {
        for (Size j = 0; j < cube.numDates(); ++j) {
            for (Size k = 0; k < cube.samples(); ++k) {
                for (Size d = 0; d < cube.depth(); ++d) {
                    cube.set(i * 1000000.0 + j + k / 1000000.0 + d * 3, i, j, k, d);
                }
            }
        }
    }
}

void checkCube(NPVCube& cube, Real tolerance) {
    // Now check each value
    for (Size i = 0; i < cube.numIds(); ++i) {
        for (Size j = 0; j < cube.numDates(); ++j) {
            for (Size k = 0; k < cube.samples(); ++k) {
                for (Size d = 0; d < cube.depth(); ++d) {
                    Real expected = i * 1000000.0 + j + k / 1000000.0 + d * 3;
                    Real actual = cube.get(i, j, k, d);
                    BOOST_CHECK_CLOSE(expected, actual, tolerance);
                }
            }
        }
    }
}

void testCube(NPVCube& cube, const std::string& cubeName, Real tolerance) {
    BOOST_TEST_MESSAGE("Testing cube " << cubeName);

    initCube(cube);

    // Check we can't set anything out of bounds
    BOOST_CHECK_THROW(cube.set(1.0, cube.numIds(), 0, 0), std::exception);
    BOOST_CHECK_THROW(cube.set(1.0, 0, cube.numDates(), 0), std::exception);
    BOOST_CHECK_THROW(cube.set(1.0, 0, 0, cube.samples()), std::exception);
    BOOST_CHECK_THROW(cube.set(1.0, "test_id", Date::todaysDate(), 0), std::exception);

    // Check we can't get anything out of bounds
    BOOST_CHECK_THROW(cube.get(cube.numIds(), 0, 0), std::exception);
    BOOST_CHECK_THROW(cube.get(0, cube.numDates(), 0), std::exception);
    BOOST_CHECK_THROW(cube.get(0, 0, cube.samples()), std::exception);
    BOOST_CHECK_THROW(cube.get("test_id", Date::todaysDate(), 0), std::exception);

    checkCube(cube, tolerance);
    // All done
}

template <class T>
void testCubeFileIO(QuantLib::ext::shared_ptr<NPVCube> cube, const std::string& cubeName, Real tolerance) {

    initCube(*cube);

    // get a random filename
    string filename = unique_path().string();
    BOOST_TEST_MESSAGE("Saving cube " << cubeName << " to file " << filename);
    saveCube(filename, NPVCubeWithMetaData{cube, nullptr, QuantLib::ext::nullopt, QuantLib::ext::nullopt});

    // Create a new Cube and load it
    BOOST_TEST_MESSAGE("Loading from file " << filename);
    auto cube2 = loadCube(filename)->cube();
    BOOST_TEST_MESSAGE("Cube " << cubeName << " loaded from file.");

    // Delete the file to make sure all reads are from memory
    std::filesystem::remove(filename);

    // Check dimensions match
    BOOST_CHECK_EQUAL(cube->numIds(), cube->numIds());
    BOOST_CHECK_EQUAL(cube->numDates(), cube->numDates());
    BOOST_CHECK_EQUAL(cube->samples(), cube->samples());
    BOOST_CHECK_EQUAL(cube->depth(), cube->depth());

    // check all values
    checkCube(*cube2, tolerance);
}

void testCubeGetSetbyDateID(NPVCube& cube, Real tolerance) {
    std::map<string, Size> ids = cube.idsAndIndexes();
    vector<Date> dates = cube.dates();
    // set value for each cube entry
    Real i = 1.0;
    for (auto [id, pos] : ids) {
        for (auto dt : dates) {
            cube.set(i, id, dt, 0);
            i++;
        }
    }
    // check the cube returns as expected
    Real j = 1.0;
    for (const auto& [id, pos]: ids) {
        for (auto dt : dates) {
            Real actual = cube.get(id, dt, 0);
            BOOST_CHECK_CLOSE(j, actual, tolerance);
            j++;
        }
    }
}

void initCube(NPVCube& cube, QuantLib::ext::shared_ptr<Portfolio>& portfolio, QuantLib::ext::shared_ptr<DateGrid>& dg) {
    // Set every (i,j,k,d) node to be i*1000000 + j + (k/1000000) + d*3
    for (const auto& [id, i]: cube.idsAndIndexes()) {
        Size dateLen = 0;
        Date tradeMaturity = portfolio->get(id)->maturity();
        while (dateLen < dg->dates().size() && dg->dates()[dateLen] < tradeMaturity) {
            dateLen++;
        }
        for (Size j = 0; j < dateLen; ++j) {
            for (Size k = 0; k < cube.samples(); ++k) {
                for (Size d = 0; d < cube.depth(); ++d) {
                    cube.set(i * 1000000.0 + j + k / 1000000.0 + d * 3, i, j, d, k);
                }
            }
        }
    }
}

void checkCube(NPVCube& cube, Real tolerance, QuantLib::ext::shared_ptr<Portfolio>& portfolio,
               QuantLib::ext::shared_ptr<DateGrid>& dg) {
    // Now check each value
    for (const auto& [id, i] : cube.idsAndIndexes()) {
        Size dateLen = 0;
        Date tradeMaturity = portfolio->get(id)->maturity();
        while (dateLen < dg->dates().size() && dg->dates()[dateLen] < tradeMaturity) {
            dateLen++;
        }
        for (Size j = 0; j < dateLen; ++j) {
            for (Size k = 0; k < cube.samples(); ++k) {
                for (Size d = 0; d < cube.depth(); ++d) {
                    Real expected = i * 1000000.0 + j + k / 1000000.0 + d * 3;
                    Real actual = cube.get(i, j, d, k);
                    BOOST_CHECK_CLOSE(expected, actual, tolerance);
                }
            }
        }
    }
}

void testCube(NPVCube& cube, const std::string& cubeName, Real tolerance, QuantLib::ext::shared_ptr<Portfolio>& portfolio,
              QuantLib::ext::shared_ptr<DateGrid>& d) {
    BOOST_TEST_MESSAGE("Testing cube " << cubeName);
    initCube(cube, portfolio, d);
    // Check we can't set anything out of bounds
    BOOST_CHECK_THROW(cube.set(1.0, cube.numIds(), 0, 0), std::exception);
    BOOST_CHECK_THROW(cube.set(1.0, 0, cube.numDates(), 0), std::exception);
    BOOST_CHECK_THROW(cube.set(1.0, 0, 0, cube.samples()), std::exception);

    // Check we can't get anything out of bounds
    BOOST_CHECK_THROW(cube.get(cube.numIds(), 0, 0), std::exception);
    BOOST_CHECK_THROW(cube.get(0, cube.numDates(), 0), std::exception);
    BOOST_CHECK_THROW(cube.get(0, 0, cube.samples()), std::exception);
    checkCube(cube, tolerance, portfolio, d);
    // All done
}

template <class T>
void testCubeFileIO(QuantLib::ext::shared_ptr<NPVCube> cube, const std::string& cubeName, Real tolerance,
                    QuantLib::ext::shared_ptr<Portfolio>& portfolio, QuantLib::ext::shared_ptr<DateGrid>& d) {

    initCube(*cube, portfolio, d);

    // get a random filename
    string filename = unique_path().string();
    BOOST_TEST_MESSAGE("Saving cube " << cubeName << " to file " << filename);
    saveCube(filename, NPVCubeWithMetaData{cube, nullptr, QuantLib::ext::nullopt, QuantLib::ext::nullopt});

    // Create a new Cube and load it
    auto cube2 = QuantLib::ext::make_shared<T>();
    BOOST_TEST_MESSAGE("Loading from file " << filename);
    cube2 = loadCube(filename)->cube();
    BOOST_TEST_MESSAGE("Cube " << cubeName << " loaded from file.");

    // Delete the file to make sure all reads are from memory
    std::filesystem::remove(filename);

    // Check dimensions match
    BOOST_CHECK_EQUAL(cube->numIds(), cube2->numIds());
    BOOST_CHECK_EQUAL(cube->numDates(), cube2->numDates());
    BOOST_CHECK_EQUAL(cube->samples(), cube2->samples());
    BOOST_CHECK_EQUAL(cube->depth(), cube2->depth());

    // check all values
    checkCube(*cube2, tolerance, portfolio, d);
}

} // namespace

// Returns an int in the interval [min, max]. Inclusive.
inline unsigned long randInt(MersenneTwisterUniformRng& rng, Size min, Size max) {
    return min + (rng.nextInt32() % (max + 1 - min));
}

inline const string& randString(MersenneTwisterUniformRng& rng, const vector<string>& strs) {
    return strs[randInt(rng, 0, strs.size() - 1)];
}
inline bool randBoolean(MersenneTwisterUniformRng& rng) { return randInt(rng, 0, 1) == 1; }

QuantLib::ext::shared_ptr<Portfolio> buildPortfolio(Size portfolioSize, QuantLib::ext::shared_ptr<EngineFactory>& factory) {

    QuantLib::ext::shared_ptr<Portfolio> portfolio(new Portfolio());

    vector<string> ccys = {"EUR", "USD", "GBP", "JPY", "CHF"};

    map<string, vector<string>> indices = {{"EUR", {"EUR-EURIBOR-6M"}},
                                           {"USD", {"USD-LIBOR-3M"}},
                                           {"GBP", {"GBP-LIBOR-6M"}},
                                           {"CHF", {"CHF-LIBOR-6M"}},
                                           {"JPY", {"JPY-LIBOR-6M"}}};

    vector<string> fixedTenors = {"6M", "1Y"};

    Size minTerm = 2;
    Size maxTerm = 30;

    Size minFixedBps = 10;
    Size maxFixedBps = 400;

    Size seed = 5; // keep this constant to ensure portfolio doesn't change
    MersenneTwisterUniformRng rng(seed);

    Date today = Settings::instance().evaluationDate();
    Calendar cal = TARGET();
    string calStr = "TARGET";
    string conv = "MF";
    string rule = "Forward";
    Size days = 2;
    string fixDC = "30/360";
    string floatDC = "ACT/365";

    vector<double> notional(1, 1000000);
    vector<double> spread(1, 0);

    for (Size i = 0; i < portfolioSize; i++) {
        Size term = portfolioSize == 1 ? 20 : randInt(rng, minTerm, maxTerm);

        // Start today +/- 1 Year
        Date startDate = portfolioSize == 1 ? cal.adjust(today) : cal.adjust(today - 365 + randInt(rng, 0, 730));
        Date endDate = cal.adjust(startDate + term * Years);

        // date 2 string
        std::ostringstream oss;
        oss << io::iso_date(startDate);
        string start(oss.str());
        oss.str("");
        oss.clear();
        oss << io::iso_date(endDate);
        string end(oss.str());

        // ccy + index
        string ccy = portfolioSize == 1 ? "EUR" : randString(rng, ccys);
        string index = portfolioSize == 1 ? "EUR-EURIBOR-6M" : randString(rng, indices[ccy]);
        string floatFreq = portfolioSize == 1 ? "6M" : index.substr(index.find('-', 4) + 1);

        // fixed details
        Real fixedRate = portfolioSize == 1 ? 0.02 : randInt(rng, minFixedBps, maxFixedBps) / 100.0;
        string fixFreq = portfolioSize == 1 ? "1Y" : randString(rng, fixedTenors);

        // envelope
        Envelope env("CP");

        // Schedules
        ScheduleData floatSchedule(ScheduleRules(start, end, floatFreq, calStr, conv, conv, rule));
        ScheduleData fixedSchedule(ScheduleRules(start, end, fixFreq, calStr, conv, conv, rule));

        bool isPayer = randBoolean(rng);

        // fixed Leg - with dummy rate
        LegData fixedLeg(QuantLib::ext::make_shared<FixedLegData>(vector<double>(1, fixedRate)), isPayer, ccy, fixedSchedule,
                         fixDC, notional);

        // float Leg
        vector<double> spreads(1, 0);
        LegData floatingLeg(QuantLib::ext::make_shared<FloatingLegData>(index, days, false, spread), !isPayer, ccy,
                            floatSchedule, floatDC, notional);

        QuantLib::ext::shared_ptr<Trade> swap(new ore::data::Swap(env, floatingLeg, fixedLeg));

        // id
        oss.clear();
        oss.str("");
        oss << "Trade_" << i + 1;
        swap->id() = oss.str();

        portfolio->add(swap);
    }
    // portfolio->save("port.xml");

    portfolio->build(factory);

    if (portfolio->size() != portfolioSize)
        BOOST_ERROR("Failed to build portfolio (got " << portfolio->size() << " expected " << portfolioSize << ")");

    // Dump stats about portfolio
    Time maturity = 0;
    DayCounter dc = ActualActual(ActualActual::ISDA);
    map<string, Size> fixedFreqs;
    map<string, Size> floatFreqs;
    for (const auto&  [tradeId, trade] : portfolio->trades()) {
        maturity += dc.yearFraction(today, trade->maturity());

        // fixed Freq
        QuantLib::ext::shared_ptr<ore::data::Swap> swap = QuantLib::ext::dynamic_pointer_cast<ore::data::Swap>(trade);
        string floatFreq = swap->legData()[0].schedule().rules().front().tenor();
        string fixFreq = swap->legData()[1].schedule().rules().front().tenor();
        QL_REQUIRE(swap->legData()[0].legType() == LegType::Floating && swap->legData()[1].legType() == LegType::Fixed,
                   "Leg mixup");
        if (fixedFreqs.find(fixFreq) == fixedFreqs.end())
            fixedFreqs[fixFreq] = 1;
        else
            fixedFreqs[fixFreq]++;
        if (floatFreqs.find(floatFreq) == floatFreqs.end())
            floatFreqs[floatFreq] = 1;
        else
            floatFreqs[floatFreq]++;
    }
    maturity /= portfolioSize;
    BOOST_TEST_MESSAGE("Portfolio Size    : " << portfolioSize);
    BOOST_TEST_MESSAGE("Average Maturity  : " << maturity);
    std::ostringstream oss;
    for (Size i = 0; i < ccys.size(); i++)
        oss << ccys[i] << " ";
    BOOST_TEST_MESSAGE("Currencies        : " << oss.str());
    // dump % breakdown of tenors
    map<string, Size>::iterator it;
    BOOST_TEST_MESSAGE("Fixed Tenors      : ");
    for (it = fixedFreqs.begin(); it != fixedFreqs.end(); ++it) {
        Real perc = 100 * it->second / (Real)portfolioSize;
        BOOST_TEST_MESSAGE("  " << it->first << "  " << perc << " %");
    }
    BOOST_TEST_MESSAGE("Floating Tenors   : ");
    for (it = floatFreqs.begin(); it != floatFreqs.end(); ++it) {
        Real perc = 100 * it->second / (Real)portfolioSize;
        BOOST_TEST_MESSAGE("  " << it->first << "  " << perc << " %");
    }

    return portfolio;
}

BOOST_FIXTURE_TEST_SUITE(OREAnalyticsTestSuite, ore::test::OreaTopLevelFixture)

BOOST_AUTO_TEST_SUITE(CubeTest)

BOOST_AUTO_TEST_CASE(testInMemoryCashflowCube) {
    const Date firstDate(1, QuantLib::Jan, 2025);
    const Date secondDate(1, QuantLib::Jan, 2026);
    const std::set<string> ids{"trade-b", "trade-a"};
    const vector<Date> dates{firstDate, secondDate};
    InMemoryCashflowCube cube(ids, dates, 2);

    BOOST_CHECK_EQUAL(cube.numIds(), 2);
    BOOST_CHECK_EQUAL(cube.numDates(), 2);
    BOOST_CHECK_EQUAL(cube.samples(), 2);
    BOOST_CHECK_EQUAL(cube.index("trade-a"), 0);
    BOOST_CHECK_EQUAL(cube.index("trade-b"), 1);
    BOOST_CHECK_EQUAL(cube.index(firstDate), 0);
    BOOST_CHECK_EQUAL(cube.index(secondDate), 1);
    BOOST_CHECK_EQUAL(cube.index(firstDate - 1), 0);
    BOOST_CHECK_EQUAL(cube.index(firstDate + 1), 1);
    BOOST_CHECK_EQUAL(cube.index(secondDate - 1), 1);
    BOOST_CHECK_EQUAL(cube.index(secondDate + 1), 2);
    const CashflowCube& baseCube = cube;
    BOOST_CHECK_EQUAL(baseCube.index(firstDate + 1), 1);
    InMemoryCashflowCube noDates(ids, {}, 2);
    BOOST_CHECK_EQUAL(noDates.index(firstDate), 0);
    BOOST_CHECK(cube.dates() == dates);
    BOOST_CHECK_THROW(InMemoryCashflowCube(ids, vector<Date>({secondDate, firstDate}), 2), std::exception);
    BOOST_CHECK_THROW(InMemoryCashflowCube(ids, vector<Date>({firstDate, firstDate}), 2), std::exception);
    BOOST_CHECK(cube.ids() == ids);
    BOOST_CHECK_EQUAL(cube.get(0, 0, 0).size(), 0);

    cube.set({"USD", 10.0}, 0, 0, 0);
    cube.set({"USD", 5.0}, 0, 0, 0);
    cube.set({"USD", -3.0}, 0, 0, 0);
    cube.set({"EUR", 2.0}, 0, 0, 0);
    cube.set({"JPY", 0.0}, 0, 0, 0);
    cube.set({"GBP", 4.0}, 1, 1, 1);

    const auto& flows = cube.get(0, 0, 0);
    BOOST_CHECK_EQUAL(flows.size(), 3);
    const auto positiveUsd = flows.find({"USD", 1.0});
    BOOST_REQUIRE(positiveUsd != flows.end());
    BOOST_CHECK_EQUAL(positiveUsd->amount, 15.0);
    const auto negativeUsd = flows.find({"USD", -1.0});
    BOOST_REQUIRE(negativeUsd != flows.end());
    BOOST_CHECK_EQUAL(negativeUsd->amount, -3.0);
    cube.set({"USD", -4.0}, 0, 0, 0);
    BOOST_CHECK_EQUAL(negativeUsd->amount, -7.0);
    BOOST_CHECK_EQUAL(flows.size(), 3);
    const auto positiveEur = flows.find({"EUR", 1.0});
    BOOST_REQUIRE(positiveEur != flows.end());
    BOOST_CHECK_EQUAL(positiveEur->amount, 2.0);
    const auto& otherFlows = cube.get(1, 1, 1);
    BOOST_REQUIRE_EQUAL(otherFlows.size(), 1);
    BOOST_CHECK_EQUAL(otherFlows.begin()->ccy, "GBP");
    BOOST_CHECK_EQUAL(otherFlows.begin()->amount, 4.0);

    const Size lastBucket = cube.index(secondDate + 1);
    BOOST_CHECK_EQUAL(lastBucket, cube.numDates());
    BOOST_CHECK(cube.get(0, lastBucket, 0).empty());
    cube.set({"CHF", 6.0}, 0, lastBucket, 0);
    cube.set({"CHF", 2.0}, 0, lastBucket, 0);
    const auto& lastBucketFlows = cube.get(0, lastBucket, 0);
    BOOST_REQUIRE_EQUAL(lastBucketFlows.size(), 1);
    BOOST_CHECK_EQUAL(lastBucketFlows.begin()->ccy, "CHF");
    BOOST_CHECK_EQUAL(lastBucketFlows.begin()->amount, 8.0);
    BOOST_CHECK(cube.get(0, lastBucket, 1).empty());
    BOOST_CHECK(cube.get(0, cube.index(secondDate), 0).empty());

    BOOST_CHECK_THROW(cube.index("missing"), std::exception);
    BOOST_CHECK_THROW(cube.get(cube.numIds(), 0, 0), std::exception);
    BOOST_CHECK_THROW(cube.get(0, cube.numDates() + 1, 0), std::exception);
    BOOST_CHECK_THROW(cube.get(0, 0, cube.samples()), std::exception);
    BOOST_CHECK_THROW(cube.set({"USD", 1.0}, cube.numIds(), 0, 0), std::exception);
    BOOST_CHECK_THROW(cube.set({"USD", 1.0}, 0, cube.numDates() + 1, 0), std::exception);
    BOOST_CHECK_THROW(cube.set({"USD", 1.0}, 0, 0, cube.samples()), std::exception);
}

BOOST_AUTO_TEST_CASE(testJointCashflowCube) {
    const Date date(1, QuantLib::Jan, 2026);
    const vector<Date> dates{date};
    auto cube1 = QuantLib::ext::make_shared<InMemoryCashflowCube>(std::set<string>{"b", "d"}, dates, 2);
    auto cube2 = QuantLib::ext::make_shared<InMemoryCashflowCube>(std::set<string>{"a", "c"}, dates, 2);
    JointCashflowCube joint(cube1, cube2);
    BOOST_CHECK_EQUAL(joint.numIds(), 4);
    BOOST_CHECK_EQUAL(joint.numDates(), 1);
    BOOST_CHECK_EQUAL(joint.samples(), 2);
    BOOST_CHECK(joint.dates() == dates);
    BOOST_CHECK_EQUAL(joint.index("a"), 0);
    BOOST_CHECK_EQUAL(joint.index("b"), 1);
    BOOST_CHECK_EQUAL(joint.index("c"), 2);
    BOOST_CHECK_EQUAL(joint.index("d"), 3);

    for (const auto& [id, index] : joint.idsAndIndexes()) {
        const auto& source = (id == "b" || id == "d") ? cube1 : cube2;
        for (Size j = 0; j <= joint.numDates(); ++j) {
            for (Size k = 0; k < joint.samples(); ++k) {
                source->set({"USD", 10.0}, source->index(id), j, k);
                joint.set({"USD", 5.0}, index, j, k);
                joint.set({"USD", -3.0}, index, j, k);
                const auto& flows = joint.get(index, j, k);
                BOOST_CHECK(&flows == &source->get(source->index(id), j, k));
                BOOST_REQUIRE_EQUAL(flows.size(), 2);
                BOOST_CHECK_EQUAL(flows.find({"USD", 1.0})->amount, 15.0);
                BOOST_CHECK_EQUAL(flows.find({"USD", -1.0})->amount, -3.0);
            }
        }
    }
    JointCashflowCube subset(cube1, cube2, {"c", "d"});
    BOOST_CHECK(subset.ids() == (std::set<string>{"c", "d"}));
    BOOST_CHECK(&subset.get(0, 1, 1) == &cube2->get(cube2->index("c"), 1, 1));
    BOOST_CHECK(&subset.get(1, 1, 1) == &cube1->get(cube1->index("d"), 1, 1));

    auto cube3 = QuantLib::ext::make_shared<InMemoryCashflowCube>(std::set<string>{"e"}, dates, 2);
    JointCashflowCube three(std::vector<QuantLib::ext::shared_ptr<CashflowCube>>{cube1, cube2, cube3});
    three.set({"EUR", 7.0}, three.index("e"), three.index(date + 1), 1);
    BOOST_CHECK_EQUAL(cube3->get(0, 1, 1).begin()->amount, 7.0);

    BOOST_CHECK_THROW(joint.get(joint.numIds(), 0, 0), std::exception);
    BOOST_CHECK_THROW(joint.set({"USD", 1.0}, joint.numIds(), 0, 0), std::exception);
    BOOST_CHECK_THROW(joint.get(0, joint.numDates() + 1, 0), std::exception);
    BOOST_CHECK_THROW(joint.set({"USD", 1.0}, 0, joint.numDates() + 1, 0), std::exception);
    BOOST_CHECK_THROW(joint.get(0, 0, joint.samples()), std::exception);
    BOOST_CHECK_THROW(joint.set({"USD", 1.0}, 0, 0, joint.samples()), std::exception);
}

BOOST_AUTO_TEST_CASE(testJointCashflowCubeErrors) {
    const Date date(1, QuantLib::Jan, 2026);
    const vector<Date> dates{date};
    auto cube = QuantLib::ext::make_shared<InMemoryCashflowCube>(std::set<string>{"a"}, dates, 2);
    auto duplicate = QuantLib::ext::make_shared<InMemoryCashflowCube>(std::set<string>{"a", "b"}, dates, 2);
    auto differentDates =
        QuantLib::ext::make_shared<InMemoryCashflowCube>(std::set<string>{"b"}, vector<Date>{date + 1}, 2);
    auto differentSamples = QuantLib::ext::make_shared<InMemoryCashflowCube>(std::set<string>{"b"}, dates, 3);
    const std::vector<QuantLib::ext::shared_ptr<CashflowCube>> noCubes;
    BOOST_CHECK_THROW(JointCashflowCube joint(noCubes), std::exception);
    BOOST_CHECK_THROW(JointCashflowCube joint(nullptr, cube), std::exception);
    BOOST_CHECK_THROW(JointCashflowCube joint(cube, nullptr), std::exception);
    BOOST_CHECK_THROW(JointCashflowCube joint(cube, duplicate, {}, true), std::exception);
    BOOST_CHECK_THROW(JointCashflowCube joint(cube, duplicate, {"a"}, true), std::exception);
    BOOST_CHECK_THROW(JointCashflowCube joint(cube, duplicate, {"missing"}), std::exception);
    BOOST_CHECK_THROW(JointCashflowCube joint(cube, differentDates), std::exception);
    BOOST_CHECK_THROW(JointCashflowCube joint(cube, differentSamples), std::exception);
    JointCashflowCube subset(cube, duplicate, {"b"});
    BOOST_CHECK_EQUAL(subset.numIds(), 1);
    BOOST_CHECK_EQUAL(subset.index("b"), 0);

    cube->set({"USD", 10.0}, cube->index("a"), 0, 0);
    duplicate->set({"USD", 5.0}, duplicate->index("a"), 0, 0);
    duplicate->set({"USD", -3.0}, duplicate->index("a"), 0, 0);
    duplicate->set({"EUR", 2.0}, duplicate->index("a"), 0, 0);
    JointCashflowCube merged(cube, duplicate);
    const auto& flows = merged.get(merged.index("a"), 0, 0);
    BOOST_REQUIRE_EQUAL(flows.size(), 3);
    BOOST_CHECK_EQUAL(flows.find({"USD", 1.0})->amount, 15.0);
    BOOST_CHECK_EQUAL(flows.find({"USD", -1.0})->amount, -3.0);
    BOOST_CHECK_EQUAL(flows.find({"EUR", 1.0})->amount, 2.0);

    JointCashflowCube custom(
        cube, duplicate, {}, false,
        [](CashflowCube::Flows& accumulated, const CashflowCube::Flows& input) {
            double total = 0.0;
            for (const auto& flow : input)
                total += flow.amount;
            if (total != 0.0) {
                if (auto it = accumulated.find({"TOTAL", total}); it != accumulated.end())
                    it->amount += total;
                else
                    accumulated.insert({"TOTAL", total});
            }
        });
    BOOST_CHECK_EQUAL(custom.get(custom.index("a"), 0, 0).begin()->amount, 14.0);
}

BOOST_AUTO_TEST_CASE(testCashflowCubeFileIO) {
    const Date firstDate(1, QuantLib::Jan, 2025);
    const std::set<string> ids{"trade-b", "trade-a"};
    for (const auto& dates : {vector<Date>{firstDate, firstDate + 365}, vector<Date>{}}) {
        InMemoryCashflowCube cube(ids, dates, 2);
        for (Size j = 0; j <= cube.numDates(); ++j) {
            cube.set({"USD", 0.12345678901234567 * (j + 1)}, 0, j, 0);
            cube.set({"USD", -987.6543210987654 * (j + 1)}, 0, j, 0);
            cube.set({"EUR", 3.0}, 0, j, 0);
            cube.set({"GBP", 4.0}, 1, j, 1);
        }
        for (const string extension : {".csv", ".txt", ".csv.gz"}) {
            const string filename = unique_path().string() + extension;
            FileCleanup cleanup{filename};
            for (unsigned int level : {1u, 9u}) {
                saveCashflowCube(filename, cube, level);
                const auto loaded = loadCashflowCube(filename);
                BOOST_CHECK(loaded->ids() == cube.ids());
                BOOST_CHECK(loaded->dates() == cube.dates());
                BOOST_CHECK_EQUAL(loaded->numDates(), cube.numDates());
                BOOST_CHECK_EQUAL(loaded->samples(), cube.samples());
                for (const auto& [id, i] : cube.idsAndIndexes()) {
                    for (Size j = 0; j <= cube.numDates(); ++j) {
                        for (Size k = 0; k < cube.samples(); ++k) {
                            const auto& expected = cube.get(i, j, k);
                            const auto& actual = loaded->get(loaded->index(id), j, k);
                            BOOST_REQUIRE_EQUAL(actual.size(), expected.size());
                            for (const auto& flow : expected) {
                                const auto it = actual.find(flow);
                                BOOST_REQUIRE(it != actual.end());
                                BOOST_CHECK_EQUAL(it->amount, flow.amount);
                            }
                        }
                    }
                }
            }
            InMemoryCashflowCube emptyCube(ids, dates, 2);
            saveCashflowCube(filename, emptyCube);
            const auto empty = loadCashflowCube(filename);
            BOOST_CHECK(empty->get(0, empty->numDates(), 0).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(testCashflowCubeFileIOErrors) {
    const string filename = unique_path().string() + ".csv";
    FileCleanup cleanup{filename};
    BOOST_CHECK_THROW(loadCashflowCube(filename), std::exception);
    InMemoryCashflowCube cube({"trade"}, {}, 1);
    BOOST_CHECK_THROW(saveCashflowCube(filename + "/cube.csv", cube), std::exception);
    for (const string record : {"0,0,0,USD,invalid", "1,0,0,USD,1", "0,1,0,USD,1", "0,0,1,USD,1",
                               "0,0,0USD,1", "0,0,0,USD,1,"}) {
        saveCashflowCube(filename, cube);
        {
            std::ofstream out(filename, std::ios::app);
            out << record << '\n';
        }
        BOOST_CHECK_THROW(loadCashflowCube(filename), std::exception);
    }
    {
        std::ofstream out(filename);
        out << "# numIds     : 1\n";
    }
    BOOST_CHECK_THROW(loadCashflowCube(filename), std::exception);
}

BOOST_AUTO_TEST_CASE(testSinglePrecisionInMemoryCube) {
    // trades, dates, samples
    std::set<string> ids {string("id")}; // the overlap doesn't matter
    vector<Date> dates(100, Date());
    Size samples = 1000;
    SinglePrecisionInMemoryCube c(Date(), ids, dates, samples);
    testCube(c, "SinglePrecisionInMemoryCube", 1e-5);
}

BOOST_AUTO_TEST_CASE(testDoublePrecisionInMemoryCube) {
    std::set<string> ids{string("id")}; // the overlap doesn't matter
    vector<Date> dates(100, Date());
    Size samples = 1000;
    DoublePrecisionInMemoryCube c(Date(), ids, dates, samples);
    testCube(c, "DoublePrecisionInMemoryCube", 1e-14);
}

BOOST_AUTO_TEST_CASE(testSinglePrecisionInMemoryCubeN) {
    std::set<string> ids{string("id")}; // the overlap doesn't matter
    vector<Date> dates(50, Date());
    Size samples = 200;
    Size depth = 6;
    SinglePrecisionInMemoryCubeN c(Date(), ids, dates, samples, depth);
    testCube(c, "SinglePrecisionInMemoryCubeN", 1e-5);
}

BOOST_AUTO_TEST_CASE(testDoublePrecisionInMemoryCubeN) {
    std::set<string> ids{string("id")}; // the overlap doesn't matter
    vector<Date> dates(50, Date());
    Size samples = 200;
    Size depth = 6;
    DoublePrecisionInMemoryCubeN c(Date(), ids, dates, samples, depth);
    testCube(c, "DoublePrecisionInMemoryCubeN", 1e-14);
}

BOOST_AUTO_TEST_CASE(testDoublePrecisionInMemoryCubeFileIO) {
    std::set<string> ids{string("id")}; // the overlap doesn't matter
    Date d(1, QuantLib::Jan, 2016);        // need a real date here
    vector<Date> dates(100, d);
    Size samples = 1000;
    auto c = QuantLib::ext::make_shared<DoublePrecisionInMemoryCube>(d, ids, dates, samples);
    testCubeFileIO<DoublePrecisionInMemoryCube>(c, "DoublePrecisionInMemoryCube", 1e-14);
}

BOOST_AUTO_TEST_CASE(testDoublePrecisionInMemoryCubeFileNIO) {
    std::set<string> ids{string("id")}; // the overlap doesn't matter
    Date d(1, QuantLib::Jan, 2016);        // need a real date here
    vector<Date> dates(50, d);
    Size samples = 200;
    Size depth = 6;
    auto c = QuantLib::ext::make_shared<DoublePrecisionInMemoryCubeN>(d, ids, dates, samples, depth);
    testCubeFileIO<DoublePrecisionInMemoryCubeN>(c, "DoublePrecisionInMemoryCubeN", 1e-14);
}

BOOST_AUTO_TEST_CASE(testInMemoryCubeGetSetbyDateID) {
    std::set<string> ids = {"id1", "id2", "id3"}; // the overlap doesn't matter
    Date today = Date::todaysDate();
    vector<Date> dates = {today + QuantLib::Period(1, QuantLib::Days), today + QuantLib::Period(2, QuantLib::Days),
                          today + QuantLib::Period(3, QuantLib::Days)};
    Size samples = 1;
    DoublePrecisionInMemoryCube cube(Date(), ids, dates, samples);
    testCubeGetSetbyDateID(cube, 1e-14);
}

BOOST_AUTO_TEST_CASE(testSinglePrecisionJaggedCube) {

    SavedSettings backup;

    Size portfolioSize = 100;
    Size depth = 10;

    Date today = Date(15, December, 2016);
    Settings::instance().evaluationDate() = today;
    string dateGridStr = "270,2W";
    QuantLib::ext::shared_ptr<DateGrid> d = QuantLib::ext::make_shared<DateGrid>(dateGridStr);

    QuantLib::ext::shared_ptr<EngineData> data = QuantLib::ext::make_shared<EngineData>();

    // Init Market
    QuantLib::ext::shared_ptr<Market> initMarket = QuantLib::ext::make_shared<testsuite::TestMarket>(today);

    data->model("EuropeanSwaption") = "BlackBachelier";
    data->engine("EuropeanSwaption") = "BlackBachelierSwaptionEngine";
    data->model("Swap") = "DiscountedCashflows";
    data->engine("Swap") = "DiscountingSwapEngine";
    data->model("FxOption") = "GarmanKohlhagen";
    data->engine("FxOption") = "AnalyticEuropeanEngine";

    QuantLib::ext::shared_ptr<EngineFactory> factory = QuantLib::ext::make_shared<EngineFactory>(data, initMarket);

    QuantLib::ext::shared_ptr<Portfolio> portfolio = buildPortfolio(portfolioSize, factory);

    Size samples = 10;
    JaggedCube<float> jaggedCube(today, portfolio, d->dates(), samples, depth);
    testCube(jaggedCube, "SinglePrecisionJaggedCube", 1e-5, portfolio, d);
    IndexManager::instance().clearHistories();
}

BOOST_AUTO_TEST_CASE(testDoublePrecisionJaggedCube) {

    SavedSettings backup;

    Size portfolioSize = 100;
    Size depth = 10;

    Date today = Date(15, December, 2016);
    Settings::instance().evaluationDate() = today;
    string dateGridStr = "270,2W";
    QuantLib::ext::shared_ptr<DateGrid> d = QuantLib::ext::make_shared<DateGrid>(dateGridStr);

    QuantLib::ext::shared_ptr<EngineData> data = QuantLib::ext::make_shared<EngineData>();

    // Init Market
    QuantLib::ext::shared_ptr<Market> initMarket = QuantLib::ext::make_shared<testsuite::TestMarket>(today);

    data->model("EuropeanSwaption") = "BlackBachelier";
    data->engine("EuropeanSwaption") = "BlackBachelierSwaptionEngine";
    data->model("Swap") = "DiscountedCashflows";
    data->engine("Swap") = "DiscountingSwapEngine";
    data->model("FxOption") = "GarmanKohlhagen";
    data->engine("FxOption") = "AnalyticEuropeanEngine";

    QuantLib::ext::shared_ptr<EngineFactory> factory = QuantLib::ext::make_shared<EngineFactory>(data, initMarket);

    QuantLib::ext::shared_ptr<Portfolio> portfolio = buildPortfolio(portfolioSize, factory);

    Size samples = 10;
    JaggedCube<double> jaggedCube(today, portfolio, d->dates(), samples, depth);
    testCube(jaggedCube, "DoublePrecisionJaggedCube", 1e-5, portfolio, d);
    IndexManager::instance().clearHistories();
}

string writeCube(const QuantLib::ext::shared_ptr<NPVCube>& cube, Size bufferSize) {
    auto report = QuantLib::ext::make_shared<InMemoryReport>(bufferSize);
    ReportWriter().writeCube(*report, cube);
    string fileName = unique_path().string();
    report->toFile(fileName);
    return fileName;
}

void diffFiles(string filename1, string filename2) {
    std::ifstream ifs1(filename1);
    std::ifstream ifs2(filename2);

    std::istream_iterator<char> b1(ifs1), e1;
    std::istream_iterator<char> b2(ifs2), e2;

    BOOST_CHECK_EQUAL_COLLECTIONS(b1, e1, b2, e2);
}

// Test the functionality of class InMemoryReport to cache data on disk
BOOST_AUTO_TEST_CASE(testInMemoryReportBuffer) {

    // Generate a cube
    std::set<string> ids{string("id")}; // the overlap doesn't matter
    vector<Date> dates(50, Date());
    Size samples = 200;
    Size depth = 6;
    auto c = QuantLib::ext::make_shared<SinglePrecisionInMemoryCubeN>(Date(), ids, dates, samples, depth);

    // From the cube, generate multiple copies of the report, each of which which will have ~60K rows.
    // Specify different values for the buffer size in InMemoryReport:
    string filename_0 = writeCube(c, 0);            // no buffering
    string filename_100 = writeCube(c, 100);
    string filename_1000 = writeCube(c, 1000);
    string filename_10000 = writeCube(c, 10000);
    string filename_100000 = writeCube(c, 100000);  // buffer size > report size, resulting in no buffering

    // Verify that buffering generates the same output as no buffering
    diffFiles(filename_0, filename_100);
    diffFiles(filename_0, filename_1000);
    diffFiles(filename_0, filename_10000);
    diffFiles(filename_0, filename_100000);
}

BOOST_AUTO_TEST_CASE(testCubeCompressionLevel) {
    std::set<string> ids{string("id")};
    Date d(1, QuantLib::Jan, 2016);
    vector<Date> dates(50, d);
    Size samples = 200;
    auto cube = QuantLib::ext::make_shared<DoublePrecisionInMemoryCube>(d, ids, dates, samples);
    initCube(*cube);

    string filename1 = unique_path().string() + ".csv.gz";
    string filename9 = unique_path().string() + ".csv.gz";

    FileCleanup cleanup1{filename1};
    FileCleanup cleanup9{filename9};

    // Save with level 1 (fastest, largest)
    saveCube(filename1, NPVCubeWithMetaData{cube, nullptr, QuantLib::ext::nullopt, QuantLib::ext::nullopt}, 1);
    // Save with level 9 (slowest, smallest)
    saveCube(filename9, NPVCubeWithMetaData{cube, nullptr, QuantLib::ext::nullopt, QuantLib::ext::nullopt}, 9);

    // Read back and verify they are both valid
    auto cube1 = loadCube(filename1)->cube();
    auto cube9 = loadCube(filename9)->cube();

    BOOST_CHECK_EQUAL(cube1->numIds(), cube->numIds());
    BOOST_CHECK_EQUAL(cube9->numIds(), cube->numIds());

    std::uintmax_t size1 = std::filesystem::file_size(filename1);
    std::uintmax_t size9 = std::filesystem::file_size(filename9);

    BOOST_TEST_MESSAGE("Saved cube level 1 size: " << size1 << " bytes");
    BOOST_TEST_MESSAGE("Saved cube level 9 size: " << size9 << " bytes");

    // Level 9 should be smaller than or equal to level 1
    BOOST_CHECK_PREDICATE(std::less_equal<std::uintmax_t>(), (size9)(size1));
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()
