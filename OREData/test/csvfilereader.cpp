/*
 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License. You should have received a
 copy of the license along with this program.
*/

#include <boost/test/unit_test.hpp>
#include <ored/utilities/csvfilereader.hpp>
#include <ql/errors.hpp>

#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>

using ore::data::CSVBufferReader;
using ore::data::CSVFileReader;
using ore::data::CSVReader;

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        std::random_device rd;
        for (unsigned i = 0; i < 20; ++i) {
            auto p = std::filesystem::temp_directory_path() /
                     ("ore-csv-reader-" + std::to_string(rd()) + "-" + std::to_string(rd()));
            if (std::filesystem::create_directory(p)) {
                path_ = p;
                return;
            }
        }
        throw std::runtime_error("Could not create CSV test directory");
    }

    ~TemporaryDirectory() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

    std::string file(const std::string& name) const { return (path_ / name).string(); }

    std::string write(const std::string& name, const std::string& contents) const {
        auto namePath = file(name);
        std::ofstream out(namePath, std::ios::binary);
        out << contents;
        out.close();
        if (!out)
            throw std::runtime_error("Could not write CSV test fixture");
        return namePath;
    }

private:
    std::filesystem::path path_;
};

struct ThrowingBuffer : std::streambuf {
    int_type underflow() override { throw std::runtime_error("simulated read failure"); }
};

} // namespace

BOOST_AUTO_TEST_SUITE(CSVReaderTests)

BOOST_AUTO_TEST_CASE(testMissingFileWithoutHeader) {
    TemporaryDirectory dir;
    auto path = dir.file("missing.csv");
    BOOST_REQUIRE(!std::filesystem::exists(path));
    BOOST_CHECK_EXCEPTION(CSVFileReader(path, false), QuantLib::Error, [&](const QuantLib::Error& e) {
        return std::string(e.what()).find(path) != std::string::npos;
    });
}

BOOST_AUTO_TEST_CASE(testMissingFileWithHeader) {
    TemporaryDirectory dir;
    auto path = dir.file("missing.csv");
    BOOST_REQUIRE(!std::filesystem::exists(path));
    BOOST_CHECK_EXCEPTION(CSVFileReader(path, true), QuantLib::Error, [&](const QuantLib::Error& e) {
        return std::string(e.what()).find(path) != std::string::npos;
    });
}

BOOST_AUTO_TEST_CASE(testDirectoryAsInput) {
    TemporaryDirectory dir;
    auto path = dir.file("directory");
    BOOST_REQUIRE(std::filesystem::create_directory(path));
    // A directory may open as a stream on some platforms but must not be read as a CSV.
    BOOST_CHECK_THROW(([&]() { CSVFileReader reader(path, false); reader.next(); })(), QuantLib::Error);
}

BOOST_AUTO_TEST_CASE(testFailedStream) {
    std::istringstream input("a,b\n");
    CSVReader reader(false);
    reader.setStream(&input);
    input.setstate(std::ios::failbit);
    BOOST_CHECK_THROW(reader.next(), QuantLib::Error);
}

BOOST_AUTO_TEST_CASE(testBadStream) {
    std::istringstream input("a,b\n");
    CSVReader reader(false);
    reader.setStream(&input);
    input.setstate(std::ios::badbit);
    BOOST_CHECK_THROW(reader.next(), QuantLib::Error);
}

BOOST_AUTO_TEST_CASE(testReadFailure) {
    ThrowingBuffer buffer;
    std::istream input(&buffer);
    CSVReader reader(false);
    reader.setStream(&input);
    BOOST_CHECK_THROW(reader.next(), QuantLib::Error);
}

BOOST_AUTO_TEST_CASE(testHeaderReadFailure) {
    ThrowingBuffer buffer;
    std::istream input(&buffer);
    CSVReader reader(true);
    BOOST_CHECK_THROW(reader.setStream(&input), QuantLib::Error);
}

BOOST_AUTO_TEST_CASE(testNormalHeaderAndEOF) {
    TemporaryDirectory dir;
    CSVFileReader reader(dir.write("data.csv", "#name,value\nA,1.25\nB,2.5"), true);
    BOOST_CHECK_EQUAL(reader.numberOfColumns(), 2);
    BOOST_CHECK(reader.hasField("value"));
    BOOST_REQUIRE(reader.next());
    BOOST_CHECK_EQUAL(reader.get("value"), "1.25");
    BOOST_REQUIRE(reader.next());
    BOOST_CHECK_EQUAL(reader.get("value"), "2.5");
    BOOST_CHECK(!reader.next());
    BOOST_CHECK(!reader.next());
}

BOOST_AUTO_TEST_CASE(testNormalWithoutHeader) {
    TemporaryDirectory dir;
    CSVFileReader reader(dir.write("data.csv", "A,1"), false);
    BOOST_REQUIRE(reader.next());
    BOOST_CHECK_EQUAL(reader.get(0), "A");
    BOOST_CHECK_EQUAL(reader.get(1), "1");
    BOOST_CHECK(!reader.next());
}

BOOST_AUTO_TEST_CASE(testEmptyFile) {
    TemporaryDirectory dir;
    CSVFileReader reader(dir.write("empty.csv", ""), false);
    BOOST_CHECK(!reader.next());
}

BOOST_AUTO_TEST_CASE(testBlankLines) {
    TemporaryDirectory dir;
    CSVFileReader reader(dir.write("blanks.csv", "\n  \nA,1\n\nB,2\n\n"), false);
    BOOST_REQUIRE(reader.next());
    BOOST_CHECK_EQUAL(reader.get(0), "A");
    BOOST_REQUIRE(reader.next());
    BOOST_CHECK_EQUAL(reader.get(0), "B");
    BOOST_CHECK(!reader.next());
}

BOOST_AUTO_TEST_CASE(testQuotedFields) {
    CSVBufferReader reader("name,value\n\"a,b\",1\n", true);
    BOOST_REQUIRE(reader.next());
    BOOST_CHECK_EQUAL(reader.get("name"), "a,b");
    BOOST_CHECK(!reader.next());
}

BOOST_AUTO_TEST_CASE(testMalformedRow) {
    TemporaryDirectory dir;
    CSVFileReader reader(dir.write("malformed.csv", "name,value\nA\n"), true);
    BOOST_CHECK_THROW(reader.next(), QuantLib::Error);
    reader.close();
}

BOOST_AUTO_TEST_SUITE_END()
