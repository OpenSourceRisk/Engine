/*
 Copyright (C) 2023 Quaternion Risk Management Ltd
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

#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <orea/cube/cube_io.hpp>
#include <orea/cube/cube_io_utils.hpp>
#include <orea/cube/inmemorycashflowcube.hpp>
#include <orea/cube/inmemorycube.hpp>

#include <ored/utilities/to_string.hpp>

#include <filesystem>
#include <boost/iostreams/device/file_descriptor.hpp>
#ifdef ORE_USE_ZLIB
#include <boost/iostreams/filter/gzip.hpp>
#endif
#include <boost/iostreams/filtering_stream.hpp>

#include <algorithm>
#include <iomanip>
#include <regex>

namespace ore {
namespace analytics {

namespace {

using namespace ore::analytics::cube_io_utils;

bool use_compression(const std::string& filename) {
#ifdef ORE_USE_ZLIB
    // assume compression for all filenames that do not end with csv or txt

    std::string extension = std::filesystem::path(filename).extension().string();
    return extension != ".csv" && extension != ".txt";
#else
    return false;
#endif
}

std::string getMetaData(const std::string& line, const std::string& tag, const bool mandatory = true) {

    // assuming a fixed width format "# tag        : <value>"

    QL_REQUIRE(!mandatory || line.substr(0, 1) == "#",
               "internal error: getMetaData(" << line << ", " << tag << "): line does not start with #");
    QL_REQUIRE(!mandatory || line.substr(2, tag.size()) == tag,
               "internal error: getMetaData(" << line << ", " << tag << ") failed, tag is not matched.");
    return line.substr(0, 1) == "#" && line.substr(2, tag.size()) == tag ? line.substr(15) : std::string();
}

} // namespace

QuantLib::ext::shared_ptr<NPVCubeWithMetaData> loadCube(const std::string& filename) {

    auto result = QuantLib::ext::make_shared<NPVCubeWithMetaData>();

    // open file

    bool gzip = use_compression(filename);
    std::ifstream in1(filename, gzip ? (std::ios::binary | std::ios::in) : std::ios::in);
    QL_REQUIRE(in1.is_open(), "Failed to open file " << filename);
    boost::iostreams::filtering_stream<boost::iostreams::input> in;
#ifdef ORE_USE_ZLIB
    if (gzip)
        in.push(boost::iostreams::gzip_decompressor());
#endif
    in.push(in1);

    // read meta data

    std::string line;

    std::getline(in, line);
    QuantLib::Date asof = ore::data::parseDate(getMetaData(line, "asof"));
    std::getline(in, line);
    Size numIds = ore::data::parseInteger(getMetaData(line, "numIds"));
    std::getline(in, line);
    Size numDates = ore::data::parseInteger(getMetaData(line, "numDates"));
    std::getline(in, line);
    Size samples = ore::data::parseInteger(getMetaData(line, "samples"));
    std::getline(in, line);
    Size depth = ore::data::parseInteger(getMetaData(line, "depth"));
    std::getline(in, line);
    bool useDoublePrecision = ore::data::parseBool(getMetaData(line, "usesDblPrc"));

    std::getline(in, line);
    getMetaData(line, "dates");
    std::vector<QuantLib::Date> dates;
    for (Size i = 0; i < numDates; ++i) {
        std::getline(in, line);
        dates.push_back(ore::data::parseDate(line.substr(2)));
    }

    std::getline(in, line);
    getMetaData(line, "ids");
    std::set<std::string> ids;
    for (Size i = 0; i < numIds; ++i) {
        std::getline(in, line);
        ids.insert(line.substr(2));
    }

    std::getline(in, line);
    if (std::string md = getMetaData(line, "scenGenDta", false); !md.empty()) {
        auto sgd = QuantLib::ext::make_shared<ScenarioGeneratorData>();
        sgd->fromXMLString(md);
        result->setScenarioGeneratorData(sgd);
        std::getline(in, line);
        DLOG("overwrite scenario generator data with meta data from cube: " << md);
    }

    if (std::string md = getMetaData(line, "storeFlows", false); !md.empty()) {
        result->setStoreFlows(parseBool(md));
        std::getline(in, line);
        DLOG("overwrite storeFlows with meta data from cube: " << md);
    }

    if (std::string md = getMetaData(line, "storeCrSt", false); !md.empty()) {
        result->storeCreditStateNPVs(parseInteger(md));
        std::getline(in, line);
        DLOG("overwrite storeCreditStateNPVs with meta data from cube: " << md);
    }

    QuantLib::ext::shared_ptr<NPVCube> cube;
    if (useDoublePrecision) {
        cube = QuantLib::ext::make_shared<InMemoryCubeOpt<double>>(asof, ids, dates, samples, depth, 0.0);
    } else {
        cube = QuantLib::ext::make_shared<InMemoryCubeOpt<float>>(asof, ids, dates, samples, depth, 0.0);
    }
    result->setCube(cube);

    Size nData = 0;
    while (!in.eof()) {
        std::getline(in, line);
        if (line.empty())
            continue;
        const char* p   = line.data();
        const char* end = p + line.size();
        Size id = 0, date = 0, sample = 0, depth = 0;
        double value = 0.0;
        QL_REQUIRE(fast_parse_size(p, end, id) && fast_parse_size(p, end, date) &&
                       fast_parse_size(p, end, sample) && fast_parse_size(p, end, depth) &&
                       fast_parse_double(p, end, value),
                   "loadCube(): invalid data line '" << line << "'");
        if (date == 0)
            cube->setT0(value, id, depth);
        else
            cube->set(value, id, date - 1, sample, depth);
        ++nData;
    }

    LOG("loaded cube from " << filename << ": asof = " << asof << ", dim = " << numIds << " x " << numDates << " x "
                            << samples << " x " << depth << ", " << nData << " data lines read.");

    return result;
}

void saveCube(const std::string& filename, const NPVCubeWithMetaData& cube, unsigned int gzipCompressionLevel) {

    // open file

    bool gzip = use_compression(filename);
    std::ofstream out1(filename, gzip ? (std::ios::binary | std::ios::out) : std::ios::out);
    boost::iostreams::filtering_stream<boost::iostreams::output> out;
#ifdef ORE_USE_ZLIB
    if (gzip)
        out.push(boost::iostreams::gzip_compressor(boost::iostreams::gzip_params(gzipCompressionLevel)));
#endif
    out.push(out1);

    // write meta data (tag width is hardcoded and used in getMetaData())

    out << "# asof       : " << ore::data::to_string(cube.cube()->asof()) << "\n";
    out << "# numIds     : " << std::to_string(cube.cube()->numIds()) << "\n";
    out << "# numDates   : " << std::to_string(cube.cube()->numDates()) << "\n";
    out << "# samples    : " << ore::data::to_string(cube.cube()->samples()) << "\n";
    out << "# depth      : " << ore::data::to_string(cube.cube()->depth()) << "\n";
    out << "# usesDblPrc : " << std::boolalpha << cube.cube()->usesDoublePrecision() << "\n";
    out << "# dates      : \n";
    for (auto const& d : cube.cube()->dates())
        out << "# " << ore::data::to_string(d) << "\n";

    out << "# ids        : \n";
    std::map<Size, std::string> ids;
    for (auto const& d : cube.cube()->idsAndIndexes()) {
        ids[d.second] = d.first;
    }
    for (auto const& d : ids) {
        out << "# " << d.second << "\n";
    }

    if (cube.scenarioGeneratorData()) {
        std::string scenGenDataXml =
            std::regex_replace(cube.scenarioGeneratorData()->toXMLString(), std::regex("\\r\\n|\\r|\\n|\\t"), "");
        out << "# scenGenDta : " << scenGenDataXml << "\n";
    }
    if (cube.storeFlows()) {
        out << "# storeFlows : " << std::boolalpha << *cube.storeFlows() << "\n";
    }
    if (cube.storeCreditStateNPVs()) {
        out << "# storeCrSt  : " << *cube.storeCreditStateNPVs() << "\n";
    }

    // write cube data
    {
        BufWriter w(out);
        static constexpr char hdr[] = "#id,date,sample,depth,value\n";
        w.write(hdr, sizeof(hdr) - 1);

        char idxBuf[128]; // sufficient for 4 x uint64 indices + commas
        char valBuf[32];  // sufficient for any double in shortest round-trip form

        for (Size i = 0; i < cube.cube()->numIds(); ++i) {
            // T0 line: "i,0,0,0,value\n"
            {
                char* p = std::to_chars(idxBuf, idxBuf + 24, i).ptr;
                *p++ = ','; *p++ = '0'; *p++ = ','; *p++ = '0'; *p++ = ','; *p++ = '0'; *p++ = ',';
                char* vp = write_double(valBuf, valBuf + sizeof(valBuf), cube.cube()->getT0(i));
                w.write(idxBuf, static_cast<std::size_t>(p - idxBuf));
                w.write(valBuf, static_cast<std::size_t>(vp - valBuf));
                w.put('\n');
            }

            char* p0_end = std::to_chars(idxBuf, idxBuf + 24, i).ptr;
            *p0_end++ = ',';
            for (Size j = 0; j < cube.cube()->numDates(); ++j) {
                char* p1_end = std::to_chars(p0_end, p0_end + 24, j + 1).ptr;
                *p1_end++ = ',';
                for (Size k = 0; k < cube.cube()->samples(); ++k) {
                    char* p2_end = std::to_chars(p1_end, p1_end + 24, k).ptr;
                    *p2_end++ = ',';
                    for (Size d = 0; d < cube.cube()->depth(); ++d) {
                        double value = cube.cube()->get(i, j, k, d);
                        if (value != 0.0) {
                            char* p3_end = std::to_chars(p2_end, p2_end + 24, d).ptr;
                            *p3_end++ = ',';
                            char* vp = write_double(valBuf, valBuf + sizeof(valBuf), value);
                            w.write(idxBuf, static_cast<std::size_t>(p3_end - idxBuf));
                            w.write(valBuf, static_cast<std::size_t>(vp - valBuf));
                            w.put('\n');
                        }
                    }
                }
            }
        }
    }
}

QuantLib::ext::shared_ptr<CashflowCube> loadCashflowCube(const std::string& filename) {
    bool gzip = use_compression(filename);
    std::ifstream in1(filename, gzip ? (std::ios::binary | std::ios::in) : std::ios::in);
    QL_REQUIRE(in1.is_open(), "Failed to open file " << filename);
    boost::iostreams::filtering_stream<boost::iostreams::input> in;
#ifdef ORE_USE_ZLIB
    if (gzip)
        in.push(boost::iostreams::gzip_decompressor());
#endif
    in.push(in1);

    std::string line;
    auto readLine = [&]() {
        QL_REQUIRE(std::getline(in, line), "loadCashflowCube(): incomplete file " << filename);
    };
    auto readSize = [&](const std::string& tag) -> Size {
        readLine();
        const auto value = ore::data::parseInteger(getMetaData(line, tag));
        QL_REQUIRE(value >= 0, "loadCashflowCube(): negative " << tag);
        return value;
    };
    const Size numIds = readSize("numIds");
    const Size numDates = readSize("numDates");
    const Size samples = readSize("samples");
    readLine();
    getMetaData(line, "dates");
    std::set<QuantLib::Date> dates;
    for (Size i = 0; i < numDates; ++i) {
        readLine();
        QL_REQUIRE(line.substr(0, 2) == "# ", "loadCashflowCube(): invalid date line '" << line << "'");
        QL_REQUIRE(dates.insert(ore::data::parseDate(line.substr(2))).second,
                   "loadCashflowCube(): duplicate date");
    }
    readLine();
    getMetaData(line, "ids");
    std::set<std::string> ids;
    std::vector<std::string> fileIds;
    for (Size i = 0; i < numIds; ++i) {
        readLine();
        QL_REQUIRE(line.substr(0, 2) == "# ", "loadCashflowCube(): invalid id line '" << line << "'");
        fileIds.push_back(line.substr(2));
        QL_REQUIRE(ids.insert(fileIds.back()).second, "loadCashflowCube(): duplicate id");
    }
    readLine();
    QL_REQUIRE(line == "#id,bucket,sample,ccy,amount", "loadCashflowCube(): invalid data header '" << line << "'");

    auto cube = QuantLib::ext::make_shared<InMemoryCashflowCube>(ids, dates, samples);
    Size nData = 0;
    while (std::getline(in, line)) {
        if (line.empty())
            continue;
        const char* p = line.data();
        const char* end = p + line.size();
        Size id = 0, bucket = 0, sample = 0;
        auto parseIndex = [&](Size& index) {
            return fast_parse_size(p, end, index) && p > line.data() && *(p - 1) == ',';
        };
        QL_REQUIRE(parseIndex(id) && parseIndex(bucket) && parseIndex(sample),
                   "loadCashflowCube(): invalid data line '" << line << "'");
        const auto comma = std::find(p, end, ',');
        QL_REQUIRE(comma != p && comma != end, "loadCashflowCube(): invalid currency in line '" << line << "'");
        CashflowCube::Flow flow{std::string(p, comma), 0.0};
        p = comma + 1;
        QL_REQUIRE(std::find(p, end, ',') == end && fast_parse_double(p, end, flow.amount) && p == end,
                   "loadCashflowCube(): invalid amount in line '" << line << "'");
        QL_REQUIRE(id < fileIds.size(), "loadCashflowCube(): id index out of bounds in line '" << line << "'");
        cube->set(flow, cube->index(fileIds[id]), bucket, sample);
        ++nData;
    }
    QL_REQUIRE(in.eof() && !in.bad(), "loadCashflowCube(): failed reading " << filename);
    LOG("loaded cashflow cube from " << filename << ": dim = " << numIds << " x " << numDates + 1 << " x "
                                     << samples << ", " << nData << " data lines read.");
    return cube;
}

void saveCashflowCube(const std::string& filename, const CashflowCube& cube, unsigned int gzipCompressionLevel) {
    bool gzip = use_compression(filename);
    std::ofstream out1(filename, gzip ? (std::ios::binary | std::ios::out) : std::ios::out);
    QL_REQUIRE(out1.is_open(), "Failed to open file " << filename);
    boost::iostreams::filtering_stream<boost::iostreams::output> out;
#ifdef ORE_USE_ZLIB
    if (gzip)
        out.push(boost::iostreams::gzip_compressor(boost::iostreams::gzip_params(gzipCompressionLevel)));
#endif
    out.push(out1);

    out << "# numIds     : " << cube.numIds() << "\n";
    out << "# numDates   : " << cube.numDates() << "\n";
    out << "# samples    : " << cube.samples() << "\n";
    out << "# dates      : \n";
    for (const auto& date : cube.dates())
        out << "# " << ore::data::to_string(date) << "\n";
    out << "# ids        : \n";
    std::map<Size, std::string> ids;
    for (const auto& [id, index] : cube.idsAndIndexes())
        ids[index] = id;
    for (const auto& [index, id] : ids)
        out << "# " << id << "\n";

    out << "#id,bucket,sample,ccy,amount\n";
    for (Size i = 0; i < cube.numIds(); ++i) {
        for (Size j = 0; j <= cube.numDates(); ++j) {
            for (Size k = 0; k < cube.samples(); ++k) {
                for (const auto& flow : cube.get(i, j, k)) {
                    QL_REQUIRE(!flow.ccy.empty() && flow.ccy.find_first_of(",\r\n") == std::string::npos,
                               "saveCashflowCube(): invalid currency '" << flow.ccy << "'");
                    char amount[32];
                    const auto end = write_double(amount, amount + sizeof(amount), flow.amount);
                    out << i << ',' << j << ',' << k << ',' << flow.ccy << ',';
                    out.write(amount, end - amount);
                    out << '\n';
                }
            }
        }
    }
    out.flush();
    QL_REQUIRE(out.good(), "saveCashflowCube(): failed writing " << filename);
    out.reset();
    out1.flush();
    QL_REQUIRE(out1.good(), "saveCashflowCube(): failed writing " << filename);
}

QuantLib::ext::shared_ptr<AggregationScenarioData> loadAggregationScenarioData(const std::string& filename) {

    // open file

    bool gzip = use_compression(filename);
    std::ifstream in1(filename, gzip ? (std::ios::binary | std::ios::in) : std::ios::in);
    QL_REQUIRE(in1.is_open(), "Failed to open file " << filename);
    boost::iostreams::filtering_stream<boost::iostreams::input> in;
#ifdef ORE_USE_ZLIB
    if (gzip)
        in.push(boost::iostreams::gzip_decompressor());
#endif
    in.push(in1);

    // read meta data

    std::string line;

    std::getline(in, line);
    Size dimDates = ore::data::parseInteger(getMetaData(line, "dimDates"));
    std::getline(in, line);
    Size dimSamples = ore::data::parseInteger(getMetaData(line, "dimSamples"));

    std::getline(in, line);
    Size numKeys = ore::data::parseInteger(getMetaData(line, "keys"));
    std::vector<std::pair<AggregationScenarioDataType, std::string>> keys;
    for (Size i = 0; i < numKeys; ++i) {
        std::getline(in, line);
        // Format: "# <keyType>,<keyName>"
        QL_REQUIRE(line.size() >= 2 && line[0] == '#' && line[1] == ' ',
                   "loadAggregationScenarioData(): invalid key line '" << line << "'");
        const char* p   = line.data() + 2;
        const char* end = line.data() + line.size();
        Size keyType = 0;
        QL_REQUIRE(fast_parse_size(p, end, keyType),
                   "loadAggregationScenarioData(): invalid key type in line '" << line << "'");
        keys.push_back(std::make_pair(AggregationScenarioDataType(keyType), std::string(p, end)));
    }

    std::getline(in, line); // header line for data

    QuantLib::ext::shared_ptr<InMemoryAggregationScenarioData> result =
        QuantLib::ext::make_shared<InMemoryAggregationScenarioData>(dimDates, dimSamples);

    std::getline(in, line); // header line for data

    Size nData = 0;
    while (!in.eof()) {
        std::getline(in, line);
        if (line.empty())
            continue;
        const char* p   = line.data();
        const char* end = p + line.size();
        Size date = 0, sample = 0, key = 0;
        double value = 0.0;
        QL_REQUIRE(fast_parse_size(p, end, date) && fast_parse_size(p, end, sample) &&
                       fast_parse_size(p, end, key) && fast_parse_double(p, end, value),
                   "loadAggregationScenarioData(): invalid data line '" << line << "'");
        QL_REQUIRE(key < keys.size(), "loadAggregationScenarioData(): invalid data line '" << line << "', key (" << key
                                                                                           << ") is out of range 0..."
                                                                                           << (keys.size() - 1));
        result->set(date - 1, sample, value, keys[key].first, keys[key].second);
        ++nData;
    }

    LOG("loaded aggregation scenario data from " << filename << ": dimDates = " << dimDates
                                                 << ", dimSamples = " << dimSamples << ", keys = " << keys.size()
                                                 << ", " << nData << " data lines read.");

    return result;
}

void saveAggregationScenarioData(const std::string& filename, const AggregationScenarioData& cube,
    unsigned int gzipCompressionLevel) {

    // open file

    bool gzip = use_compression(filename);
    std::ofstream out1(filename, gzip ? (std::ios::binary | std::ios::out) : std::ios::out);
    boost::iostreams::filtering_stream<boost::iostreams::output> out;
#ifdef ORE_USE_ZLIB
    if (gzip)
        out.push(boost::iostreams::gzip_compressor(boost::iostreams::gzip_params(gzipCompressionLevel)));
#endif
    out.push(out1);

    // write meta data (tag width is hardcoded and used in getMetaData())

    out << "# dimDates   : " << std::to_string(cube.dimDates()) << "\n";
    out << "# dimSamples : " << std::to_string(cube.dimSamples()) << "\n";

    auto keys = cube.keys();

    out << "# keys       : " << std::to_string(keys.size()) << "\n";
    for (auto const& k : keys) {
        out << "# " << (unsigned int)k.first << "," << k.second << "\n";
    }

    // write data
    {
        BufWriter w(out);
        static constexpr char hdr[] = "#date,sample,key,value\n";
        w.write(hdr, sizeof(hdr) - 1);

        char lineBuf[128]; // date + sample + key + value + 3 commas + newline
        for (Size i = 0; i < cube.dimDates(); ++i) {
            for (Size j = 0; j < cube.dimSamples(); ++j) {
                for (Size k = 0; k < keys.size(); ++k) {
                    char* p = lineBuf;
                    p = std::to_chars(p, p + 20, i + 1).ptr; *p++ = ',';
                    p = std::to_chars(p, p + 20, j).ptr;     *p++ = ',';
                    p = std::to_chars(p, p + 20, k).ptr;     *p++ = ',';
                    p = write_double(p, p + 32,
                                     cube.get(i, j, keys[k].first, keys[k].second));
                    *p++ = '\n';
                    w.write(lineBuf, static_cast<std::size_t>(p - lineBuf));
                }
            }
        }
    }
}

} // namespace analytics
} // namespace ore
