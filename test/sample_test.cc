// Runs the shipped samples through the real components, so the documentation,
// the samples and the contract cannot drift apart.

#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/commit_history.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/key_event.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/service.h>
#include <rime/translation.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#if defined(__linux__)
#include <unistd.h>
#endif

#include "commit_history_text.h"
#include "gear/js_filter.h"
#include "gear/js_processor.h"
#include "gear/js_segmentor.h"
#include "gear/js_translator.h"
#include "gear_fixture.h"

#ifndef RIME_JS_SAMPLE_DIR
#error "RIME_JS_SAMPLE_DIR must point at the sample directory"
#endif

namespace rime {
namespace js {
namespace test {
namespace {

const std::filesystem::path kSampleDir = RIME_JS_SAMPLE_DIR;

// Resident set size, for the lookup-table prototype's cost report. Other
// platforms run the functional part of the test without the number.
long RssBytes() {
#if defined(__linux__)
    std::ifstream statm("/proc/self/statm");
    long size = 0;
    long resident = 0;
    if (!(statm >> size >> resident))
        return 0;
    return resident * sysconf(_SC_PAGESIZE);
#else
    return 0;
#endif
}

class SampleTest : public GearTest {
protected:
    void SetUp() override {
        GearTest::SetUp();
        host_->runtime()->SetSearchPaths({kSampleDir / "js"});
    }

    // Walks a translation and returns the text of every candidate.
    std::vector<std::string> Texts(an<Translation> translation) {
        std::vector<std::string> texts;
        while (translation && !translation->exhausted()) {
            if (const an<Candidate> candidate = translation->Peek()) {
                texts.push_back(candidate->text());
            }
            translation->Next();
        }
        return texts;
    }

    // A real en2cn/cn2en dictionary is "word<TAB>info". Flip the columns so
    // the prototype's second-column key is the word, matching what the real
    // filter looks up, and measure the table construction alone.
    bool MeasureDictionary(const std::filesystem::path& source,
                           const std::string& label) {
        std::ifstream in(source, std::ios::binary);
        if (!in)
            return false;

        const std::filesystem::path table = directory_ / (label + ".tsv");
        std::ofstream out(table, std::ios::binary);
        if (!out)
            return false;

        size_t rows = 0;
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#')
                continue;
            const size_t tab = line.find('\t');
            if (tab == std::string::npos || tab == 0)
                continue;
            std::string word = line.substr(0, tab);
            std::string info = line.substr(tab + 1);
            if (!info.empty() && info.back() == '\r')
                info.pop_back();
            if (word.empty() || info.empty())
                continue;
            for (char& ch : info) {
                if (ch == '\t')
                    ch = ' ';
            }
            out << info << '\t' << word << '\n';
            ++rows;
        }
        out.close();
        if (rows == 0)
            return false;

        const auto size = std::filesystem::file_size(table);
        engine_->schema()->config()->SetString("search_filter/table",
                                               table.string());
        const long before = RssBytes();
        const auto started = std::chrono::steady_clock::now();
        JsFilter filter(TicketFor("search_filter"), host_);
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started)
                .count();
        const long after = RssBytes();
        const long peak = after > before ? after - before : 0;
        host_->runtime()->GarbageCollect();
        const long settled = RssBytes();
        const long steady = settled > before ? settled - before : 0;
        (void)filter;

        std::cout << "[ " << label << " ] " << rows << " rows, "
                  << size / (1024 * 1024) << " MiB table: " << elapsed
                  << " ms, RSS +" << peak / (1024 * 1024) << " MiB, after GC +"
                  << steady / (1024 * 1024) << " MiB\n";
        RecordProperty(label + "_rows", static_cast<int>(rows));
        RecordProperty(label + "_load_ms", static_cast<int>(elapsed));
        RecordProperty(label + "_rss_peak_mib",
                       static_cast<int>(peak / (1024 * 1024)));
        RecordProperty(label + "_rss_steady_mib",
                       static_cast<int>(steady / (1024 * 1024)));
        return true;
    }
};

TEST_F(SampleTest, DateTranslator) {
    JsTranslator translator(TicketFor("date_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("date", Segment(0, 4)));
    ASSERT_EQ(texts.size(), 2U);
    EXPECT_TRUE(std::regex_match(texts[0], std::regex("\\d{4}-\\d{2}-\\d{2}")))
        << texts[0];
    EXPECT_NE(texts[1].find("年"), std::string::npos) << texts[1];
}

TEST_F(SampleTest, TimeTranslator) {
    JsTranslator translator(TicketFor("time_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("time", Segment(0, 4)));
    ASSERT_EQ(texts.size(), 1U);
    EXPECT_TRUE(std::regex_match(texts[0], std::regex("\\d{2}:\\d{2}:\\d{2}")))
        << texts[0];
}

TEST_F(SampleTest, NumberTranslator) {
    JsTranslator translator(TicketFor("number_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("/123", Segment(0, 4)));
    ASSERT_EQ(texts.size(), 1U);
    EXPECT_EQ(texts[0], "壹佰贰拾叁");
}

TEST_F(SampleTest, UnicodeTranslator) {
    JsTranslator translator(TicketFor("unicode_translator"), host_);

    Segment segment(0, 5);
    segment.tags.insert("unicode");
    const std::vector<std::string> texts =
        Texts(translator.Query("U62fc", segment));
    // The character itself, then the sixteen codes that extend "62fc" by one
    // more hex digit.
    ASSERT_EQ(texts.size(), 17U);
    EXPECT_EQ(texts[0], "拼");
    EXPECT_EQ(texts[1], "\U00062FC0");

    // A segment without the tag is not this translator's business.
    EXPECT_FALSE(translator.Query("U62fc", Segment(0, 5)));

    Segment too_large(0, 7);
    too_large.tags.insert("unicode");
    const std::vector<std::string> rejected =
        Texts(translator.Query("U110000", too_large));
    ASSERT_EQ(rejected.size(), 1U);
    EXPECT_EQ(rejected[0], "数值超限！");
}

TEST_F(SampleTest, Corrector) {
    JsFilter filter(TicketFor("corrector"), host_);
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 2, "馄饨", "［hun dun］"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "其他", "［qi ta］"));
    CandidateList candidates;
    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->comment(), "hún tun");
    ASSERT_TRUE(result->Next());
    EXPECT_EQ(result->Peek()->comment(), "");
}

TEST_F(SampleTest, ReduceEnglishFilter) {
    engine_->schema()->config()->SetInt("reduce_english_filter/idx", 2);
    JsFilter filter(TicketFor("reduce_english_filter"), host_);
    engine_->context()->set_input("aid");
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 3, "aid"));
    source->Append(New<SimpleCandidate>("abc", 0, 3, "中"));
    source->Append(New<SimpleCandidate>("abc", 0, 3, "said"));
    CandidateList candidates;
    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "中");
    ASSERT_TRUE(result->Next());
    EXPECT_EQ(result->Peek()->text(), "aid");
    ASSERT_TRUE(result->Next());
    EXPECT_EQ(result->Peek()->text(), "said");
}

TEST_F(SampleTest, SortByPinyin) {
    JsFilter filter(TicketFor("sort_by_pinyin"), host_);
    engine_->context()->set_input("nihao");

    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("table", 0, 5, "你", "［ni］"));
    source->Append(New<SimpleCandidate>("table", 0, 5, "尼", "［ni］"));
    // The accented form comes from cn2en; it compares as the same reading.
    source->Append(New<SimpleCandidate>("table", 0, 5, "你好", "〖nǐ hǎo〗"));
    source->Append(
        New<SimpleCandidate>("user_phrase", 0, 5, "拟好", "［ni hao］"));

    CandidateList candidates;
    EXPECT_EQ(Texts(filter.Apply(source, &candidates)),
              (std::vector<std::string>{"你好", "你", "尼", "拟好"}));

    // A one-letter code says too little to reorder.
    engine_->context()->set_input("n");
    auto short_source = New<FifoTranslation>();
    short_source->Append(New<SimpleCandidate>("table", 0, 1, "你", "［ni］"));
    short_source->Append(New<SimpleCandidate>("table", 0, 1, "尼", "［ni］"));
    CandidateList short_candidates;
    EXPECT_EQ(Texts(filter.Apply(short_source, &short_candidates)),
              (std::vector<std::string>{"你", "尼"}));
}

TEST_F(SampleTest, SearchFilterPrototype) {
    // The real radical table has about 40,000 rows. Generate the same size so
    // the load time and RSS delta mean something for the LevelDb decision.
    const std::filesystem::path table = directory_ / "radical.tsv";
    {
        std::ofstream out(table, std::ios::binary);
        ASSERT_TRUE(out);
        for (int i = 0; i < 40000; ++i) {
            char word[16];
            char code[16];
            std::snprintf(word, sizeof(word), "w%05d", i);
            std::snprintf(code, sizeof(code), "c%05d", i);
            out << word << '\t' << code << '\n';
        }
    }
    engine_->schema()->config()->SetString("search_filter/table",
                                           table.string());

    const long rss_before = RssBytes();
    const auto started = std::chrono::steady_clock::now();
    JsFilter filter(TicketFor("search_filter"), host_);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    const long rss_after = RssBytes();
    const long delta = rss_after > rss_before ? rss_after - rss_before : 0;
    std::cout << "[ search_filter ] 40000 rows: " << elapsed << " ms, RSS +"
              << delta / (1024 * 1024) << " MiB\n";
    RecordProperty("load_ms", static_cast<int>(elapsed));
    RecordProperty("rss_delta_mib", static_cast<int>(delta / (1024 * 1024)));

    engine_->context()->set_input("nihao`c12345");
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("table", 0, 12, "w12345"));
    source->Append(New<SimpleCandidate>("table", 0, 12, "其他"));
    source->Append(New<SimpleCandidate>("table", 0, 12, "w00000"));

    CandidateList candidates;
    EXPECT_EQ(Texts(filter.Apply(source, &candidates)),
              (std::vector<std::string>{"w12345", "其他", "w00000"}));

    // Without a conductor the table has nothing to say.
    engine_->context()->set_input("nihao");
    auto plain = New<FifoTranslation>();
    plain->Append(New<SimpleCandidate>("table", 0, 5, "w12345"));
    plain->Append(New<SimpleCandidate>("table", 0, 5, "其他"));
    CandidateList unchanged;
    EXPECT_EQ(Texts(filter.Apply(plain, &unchanged)),
              (std::vector<std::string>{"w12345", "其他"}));
}

TEST_F(SampleTest, SearchTableEn2CnCost) {
    const char* source = std::getenv("RIME_JS_EN2CN_PATH");
    if (source == nullptr)
        GTEST_SKIP() << "set RIME_JS_EN2CN_PATH";
    ASSERT_TRUE(MeasureDictionary(source, "en2cn"));
}

TEST_F(SampleTest, SearchTableCn2EnCost) {
    const char* source = std::getenv("RIME_JS_CN2EN_PATH");
    if (source == nullptr)
        GTEST_SKIP() << "set RIME_JS_CN2EN_PATH";
    ASSERT_TRUE(MeasureDictionary(source, "cn2en"));
}

TEST_F(SampleTest, EnSpacer) {
    JsFilter filter(TicketFor("en_spacer"), host_);
    engine_->context()->commit_history().push_back(
        CommitRecord("en_spacer", "hello"));
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 3, "world"));
    source->Append(New<SimpleCandidate>("abc", 0, 3, "你好"));
    CandidateList candidates;
    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), " world");
    ASSERT_TRUE(result->Next());
    EXPECT_EQ(result->Peek()->text(), "你好");
}

TEST_F(SampleTest, CnEnSpacer) {
    JsFilter filter(TicketFor("cn_en_spacer"), host_);
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 5, "VIP中P"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "你好"));
    CandidateList candidates;
    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "VIP 中 P");
    ASSERT_TRUE(result->Next());
    EXPECT_EQ(result->Peek()->text(), "你好");
}

TEST_F(SampleTest, VFilter) {
    JsFilter filter(TicketFor("v_filter"), host_);
    engine_->context()->set_input("va");
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 2, "van"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "ā"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "vain"));
    CandidateList candidates;
    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "ā");
    ASSERT_TRUE(result->Next());
    EXPECT_EQ(result->Peek()->text(), "van");
    ASSERT_TRUE(result->Next());
    EXPECT_EQ(result->Peek()->text(), "vain");
}

TEST_F(SampleTest, NumberTranslatorShowsEveryForm) {
    JsTranslator translator(TicketFor("sbsrf_number_translator"), host_);
    an<Translation> number = translator.Query("o2026", Segment(0, 5));
    ASSERT_TRUE(number);
    ASSERT_TRUE(number->Peek());
    EXPECT_EQ(number->Peek()->text(), "二千零二十六");
    ASSERT_TRUE(number->Next());
    EXPECT_EQ(number->Peek()->text(), "贰仟零贰拾陆");

    an<Translation> date = translator.Query("o2026n1y1r", Segment(0, 11));
    ASSERT_TRUE(date);
    ASSERT_TRUE(date->Peek());
    EXPECT_EQ(date->Peek()->text(), "二零二六年一月一日");
    ASSERT_TRUE(date->Next());
    EXPECT_EQ(date->Peek()->text(), "二〇二六年一月一日");
}

TEST_F(SampleTest, DatetimeTranslator) {
    JsTranslator translator(TicketFor("datetime_translator"), host_);

    std::vector<std::string> date =
        Texts(translator.Query("orq", Segment(0, 3)));
    ASSERT_EQ(date.size(), 3U);
    EXPECT_TRUE(std::regex_match(date[1], std::regex("\\d{4}-\\d{2}-\\d{2}")))
        << date[1];

    std::vector<std::string> clock =
        Texts(translator.Query("osj", Segment(0, 3)));
    ASSERT_EQ(clock.size(), 3U);
    EXPECT_TRUE(std::regex_match(clock[1], std::regex("\\d{2}:\\d{2}:\\d{2}")))
        << clock[1];

    std::vector<std::string> week =
        Texts(translator.Query("oxq", Segment(0, 3)));
    ASSERT_EQ(week.size(), 1U);
    EXPECT_EQ(week[0].substr(0, 6), "星期");

    EXPECT_EQ(Texts(translator.Query("ors", Segment(0, 3))).size(), 6U);

    std::vector<std::string> lunar =
        Texts(translator.Query("onl", Segment(0, 3)));
    ASSERT_EQ(lunar.size(), 3U);
    EXPECT_NE(lunar[0].find("年"), std::string::npos);
    // The zodiac year carries both the stem and the branch: 6 bytes before
    // "（".
    const auto zodiac = lunar[1].find("（");
    ASSERT_NE(zodiac, std::string::npos) << lunar[1];
    EXPECT_EQ(zodiac, 6U) << lunar[1];
    EXPECT_NE(lunar[1].find("）年", zodiac), std::string::npos) << lunar[1];
}

TEST_F(SampleTest, RandomTools) {
    JsTranslator translator(TicketFor("random_tools"), host_);
    an<Translation> uuid = translator.Query("/uuid", Segment(0, 5));
    ASSERT_TRUE(uuid);
    ASSERT_TRUE(uuid->Peek());
    EXPECT_TRUE(std::regex_match(
        uuid->Peek()->text(), std::regex("[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-"
                                         "[89ab][0-9a-f]{3}-[0-9a-f]{12}")));
    ASSERT_TRUE(uuid->Next());
    EXPECT_EQ(uuid->Peek()->text(), std::string(uuid->Peek()->text()));
    EXPECT_TRUE(
        std::regex_match(uuid->Peek()->text(), std::regex("[0-9A-F-]{36}")));
    ASSERT_TRUE(uuid->Next());
    EXPECT_EQ(uuid->Peek()->text().size(), 32U);

    an<Translation> ulid = translator.Query("/ulid", Segment(0, 5));
    ASSERT_TRUE(ulid);
    ASSERT_TRUE(ulid->Peek());
    EXPECT_TRUE(std::regex_match(ulid->Peek()->text(),
                                 std::regex("[0-9A-HJKMNP-TV-Z]{26}")));

    an<Translation> passwords = translator.Query("/mima", Segment(0, 5));
    ASSERT_TRUE(passwords);
    std::vector<size_t> sizes;
    while (passwords->Peek()) {
        sizes.push_back(passwords->Peek()->text().size());
        passwords->Next();
    }
    EXPECT_EQ(sizes, (std::vector<size_t>{6, 8, 10, 16}));
}

TEST_F(SampleTest, UuidTranslator) {
    JsTranslator translator(TicketFor("uuid_translator"), host_);
    an<Translation> translation = translator.Query("uuid", Segment(0, 4));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_TRUE(
        std::regex_match(translation->Peek()->text(),
                         std::regex("[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-["
                                    "89ab][0-9a-f]{3}-[0-9a-f]{12}")))
        << translation->Peek()->text();
}

TEST_F(SampleTest, LunarTranslator) {
    JsTranslator translator(TicketFor("lunar_translator"), host_);
    Segment segment(0, 9);
    segment.tags.insert("gregorian_to_lunar");

    an<Translation> translation = translator.Query("N20240210", segment);
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "甲辰龙年正月初一");
    EXPECT_EQ(translation->Peek()->comment(), "星期六");
    EXPECT_EQ(translation->Peek()->quality(), 99999);

    Segment winter(0, 9);
    winter.tags.insert("gregorian_to_lunar");
    an<Translation> term = translator.Query("N20241221", winter);
    ASSERT_TRUE(term);
    ASSERT_TRUE(term->Peek());
    EXPECT_EQ(term->Peek()->text(), "甲辰龙年冬月廿一");
    EXPECT_EQ(term->Peek()->comment(), "星期六 冬至");

    Segment early(0, 9);
    early.tags.insert("gregorian_to_lunar");
    an<Translation> rejected = translator.Query("N18990101", early);
    ASSERT_TRUE(rejected);
    ASSERT_TRUE(rejected->Peek());
    EXPECT_EQ(rejected->Peek()->text(), "错误");

    // Without the tag and without the prefix, the input belongs elsewhere.
    EXPECT_FALSE(translator.Query("N20240210", Segment(0, 9)));
}

TEST_F(SampleTest, EnglishCaseTranslator) {
    JsTranslator translator(TicketFor("english_case_translator"), host_);
    Context* context = engine_->context();

    // Off unless the schema asked for English: "w" belongs to the dictionaries.
    EXPECT_FALSE(translator.Query("w", Segment(0, 1)));

    context->set_option("english", true);
    an<Translation> translation = translator.Query("w", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "w");
    ASSERT_TRUE(translation->Next());
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "W");
    EXPECT_FALSE(translation->Next());

    // The other way round: typing the capital keeps it first.
    an<Translation> upper = translator.Query("W", Segment(0, 1));
    ASSERT_TRUE(upper);
    ASSERT_TRUE(upper->Peek());
    EXPECT_EQ(upper->Peek()->text(), "W");
    ASSERT_TRUE(upper->Next());
    EXPECT_EQ(upper->Peek()->text(), "w");

    // ascii_mode hands the letter to the application, so it offers nothing.
    context->set_option("ascii_mode", true);
    EXPECT_FALSE(translator.Query("w", Segment(0, 1)));

    // Only a single letter; anything longer is a word, not a case question.
    context->set_option("ascii_mode", false);
    EXPECT_FALSE(translator.Query("ww", Segment(0, 2)));
}

TEST_F(SampleTest, CalculatorTranslator) {
    JsTranslator translator(TicketFor("calculator_translator"), host_);
    Segment segment(0, 6);
    segment.tags.insert("calculator");

    const std::vector<std::string> texts =
        Texts(translator.Query("=1+2*3", segment));
    ASSERT_EQ(texts.size(), 2U);
    EXPECT_EQ(texts[0], "7");
    EXPECT_EQ(texts[1], "1+2*3=7");

    // A malformed expression is reported rather than thrown away silently.
    const std::vector<std::string> broken =
        Texts(translator.Query("=1/0", segment));
    ASSERT_EQ(broken.size(), 1U);
    EXPECT_EQ(broken[0], "1/0");

    // Without the tag, the prefix means nothing.
    EXPECT_FALSE(translator.Query("=1+2", Segment(0, 4)));
}

TEST_F(SampleTest, DateSegmentor) {
    JsSegmentor segmentor(TicketFor("date_segmentor"), host_);
    Segmentation segmentation;
    segmentation.Reset("2026-01-31");
    EXPECT_TRUE(segmentor.Proceed(&segmentation));
    ASSERT_EQ(segmentation.size(), 1U);
    EXPECT_EQ(segmentation[0].start, 0U);
    EXPECT_EQ(segmentation[0].end, 10U);
    EXPECT_TRUE(segmentation[0].HasTag("date"));

    Segmentation untouched;
    untouched.Reset("abc");
    EXPECT_TRUE(segmentor.Proceed(&untouched));
    EXPECT_TRUE(untouched.empty());
}

TEST_F(SampleTest, DropShortFilter) {
    JsFilter filter(TicketFor("drop_short_filter"), host_);
    Segment segment(0, 2);
    segment.tags.insert("abc");
    EXPECT_TRUE(filter.AppliesToSegment(&segment));

    CandidateList candidates;
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 2, "a"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "ab", "kept"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "cd"));

    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "ab");
    EXPECT_EQ(result->Peek()->comment(), "kept");

    ASSERT_TRUE(result->Next());
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "cd");
    EXPECT_EQ(result->Peek()->comment(), "筛");

    EXPECT_FALSE(result->Next());
}

TEST_F(SampleTest, IsInUserDictFilter) {
    engine_->schema()->config()->SetString("is_in_user_dict", "true");
    JsFilter filter(TicketFor("is_in_user_dict"), host_);

    CandidateList candidates;
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("user_table", 0, 2, "我", "mine"));
    source->Append(New<SimpleCandidate>("table", 0, 2, "你", ""));
    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "我");
    EXPECT_EQ(result->Peek()->comment(), "mine*");
    ASSERT_TRUE(result->Next());
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "你");
    EXPECT_EQ(result->Peek()->comment(), "");
}

TEST_F(SampleTest, LongWordFilter) {
    JsFilter filter(TicketFor("long_word_filter"), host_);

    // The defaults are count 2 and idx 4: the first three candidates stay
    // where they are, and the next two words longer than the first candidate
    // move up to the fourth place.
    CandidateList candidates;
    auto source = New<FifoTranslation>();
    for (const char* text : {"a", "b", "c", "西安", "提案", "词"}) {
        source->Append(New<SimpleCandidate>("abc", 0, 2, text));
    }

    const std::vector<std::string> texts =
        Texts(filter.Apply(source, &candidates));
    EXPECT_EQ(texts,
              (std::vector<std::string>{"a", "b", "c", "西安", "提案", "词"}));

    // Past the first three, a word that is not longer than the first
    // candidate waits until the promoted words have gone by.
    CandidateList held_candidates;
    auto held_source = New<FifoTranslation>();
    for (const char* text : {"阿", "八", "擦", "啊", "西安", "提案"}) {
        held_source->Append(New<SimpleCandidate>("abc", 0, 2, text));
    }
    EXPECT_EQ(
        Texts(filter.Apply(held_source, &held_candidates)),
        (std::vector<std::string>{"阿", "八", "擦", "西安", "提案", "啊"}));
}

TEST_F(SampleTest, SelectKeyCommentFilter) {
    engine_->schema()->set_select_keys("12345");

    JsFilter filter(TicketFor("select_key_comment_filter"), host_);
    Segment segment(0, 2);
    segment.tags.insert("abc");
    EXPECT_TRUE(filter.AppliesToSegment(&segment));

    CandidateList candidates;
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 2, "a"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "b", "kept"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "c"));

    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->comment(), "1");

    ASSERT_TRUE(result->Next());
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->comment(), "2 kept");

    ASSERT_TRUE(result->Next());
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->comment(), "3");

    EXPECT_FALSE(result->Next());
}

TEST_F(SampleTest, PinCandFilter) {
    const auto type = [this](const std::string& text) {
        engine_->context()->composition().Reset(text);
    };

    auto list = New<ConfigList>();
    list->Append(New<ConfigValue>("le\t了 啦"));
    list->Append(New<ConfigValue>("ni hao\t你好"));
    ASSERT_TRUE(engine_->schema()->config()->SetItem("pin_cand_filter", list));

    JsFilter filter(TicketFor("pin_cand_filter"), host_);
    CandidateList candidates;
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("le", 0, 2, "乐", "", "le"));
    source->Append(New<SimpleCandidate>("le", 0, 2, "了", "", "le"));
    source->Append(New<SimpleCandidate>("le", 0, 2, "啦", "", "le"));
    type("le");
    EXPECT_EQ(Texts(filter.Apply(source, &candidates)),
              (std::vector<std::string>{"了", "啦", "乐"}));

    // "ni hao" also matches the short form "nih".
    CandidateList short_candidates;
    auto short_source = New<FifoTranslation>();
    short_source->Append(New<SimpleCandidate>("nih", 0, 3, "你", "", "nih"));
    short_source->Append(New<SimpleCandidate>("nih", 0, 3, "你好", "", "nih"));
    type("nih");
    EXPECT_EQ(Texts(filter.Apply(short_source, &short_candidates)),
              (std::vector<std::string>{"你好", "你"}));

    // Two lines can answer to the same short form; both are pinned.
    auto shared_list = New<ConfigList>();
    shared_list->Append(New<ConfigValue>("da zhuan\t大专"));
    shared_list->Append(New<ConfigValue>("da zhong\t大众"));
    ASSERT_TRUE(
        engine_->schema()->config()->SetItem("pin_cand_filter", shared_list));
    JsFilter shared(TicketFor("pin_cand_filter"), host_);

    CandidateList shared_candidates;
    auto shared_source = New<FifoTranslation>();
    for (const char* text : {"大", "大众", "大专"}) {
        shared_source->Append(
            New<SimpleCandidate>("daz", 0, 3, text, "", "daz"));
    }
    type("daz");
    EXPECT_EQ(Texts(shared.Apply(shared_source, &shared_candidates)),
              (std::vector<std::string>{"大专", "大众", "大"}));

    // A candidate whose code is the whole typed input is the best one for it,
    // so it comes out ahead of the pinned candidate that preceded it.
    auto single_list = New<ConfigList>();
    single_list->Append(New<ConfigValue>("l\t了 啦"));
    ASSERT_TRUE(
        engine_->schema()->config()->SetItem("pin_cand_filter", single_list));
    JsFilter single(TicketFor("pin_cand_filter"), host_);

    CandidateList mixed_candidates;
    auto mixed_source = New<FifoTranslation>();
    mixed_source->Append(New<SimpleCandidate>("le", 0, 2, "了", "", "l"));
    mixed_source->Append(New<SimpleCandidate>("le", 0, 2, "乐", "", "le"));
    mixed_source->Append(New<SimpleCandidate>("le", 0, 2, "啦", "", "l"));
    type("le");
    EXPECT_EQ(Texts(single.Apply(mixed_source, &mixed_candidates)),
              (std::vector<std::string>{"乐", "了", "啦"}));
}

TEST_F(SampleTest, KeyBinder) {
    // Bindings are read from the schema's own key_binder section, the way a
    // user's config writes them. This is the part rime's stock key_binder
    // cannot do: a binding conditioned on the input.
    auto bindings = New<ConfigList>();
    auto guarded = New<ConfigMap>();
    guarded->Set("accept", New<ConfigValue>("Control+p"));
    guarded->Set("match", New<ConfigValue>("^[a-z]{1,4}$"));
    guarded->Set("send_sequence", New<ConfigValue>("{Up}"));
    bindings->Append(guarded);
    auto punctuated = New<ConfigMap>();
    // A key named by its character rather than its rime name: both spellings
    // parse to the same key.
    punctuated->Set("accept", New<ConfigValue>("`"));
    punctuated->Set("send_sequence", New<ConfigValue>("{BackSpace}{a}"));
    bindings->Append(punctuated);
    auto switched = New<ConfigMap>();
    switched->Set("accept", New<ConfigValue>("Control+t"));
    switched->Set("send_sequence",
                  New<ConfigValue>("{option:simplified=toggle}"));
    bindings->Append(switched);
    // A sent key that another binding would also catch: the sequence must not
    // start a second round of bindings.
    auto sender = New<ConfigMap>();
    sender->Set("accept", New<ConfigValue>("Control+a"));
    sender->Set("send_sequence", New<ConfigValue>("{b}"));
    bindings->Append(sender);
    auto chained = New<ConfigMap>();
    chained->Set("accept", New<ConfigValue>("b"));
    chained->Set("send_sequence", New<ConfigValue>("{c}"));
    bindings->Append(chained);
    // A named key in a sequence is one key, not its letters.
    auto spacers = New<ConfigMap>();
    spacers->Set("accept", New<ConfigValue>("Control+s"));
    spacers->Set("send_sequence", New<ConfigValue>("{space}"));
    bindings->Append(spacers);

    // A schema-driven component is loaded by the process-wide host, whose
    // search path is the user's js directory, so put the shipped sample there
    // the way a deployment would.
    std::ifstream sample(kSampleDir / "js" / "key_binder.js");
    ASSERT_TRUE(sample);
    std::stringstream source;
    source << sample.rdbuf();
    WriteFile(
        std::filesystem::path(Service::instance().deployer().user_data_dir) /
            "js" / "key_binder.js",
        source.str());

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("schema/schema_id", "sample_binder"));
    ASSERT_TRUE(config->SetInt("menu/page_size", 5));
    ASSERT_TRUE(config->SetItem("key_binder/bindings", bindings));
    auto tags = New<ConfigList>();
    tags->Append(New<ConfigValue>("abc"));
    ASSERT_TRUE(config->SetItem("key_binder/tags", tags));
    auto processors = New<ConfigList>();
    processors->Append(New<ConfigValue>("js_processor@key_binder"));
    ASSERT_TRUE(config->SetItem("engine/processors", processors));
    engine_->ApplySchema(engine_->schema());

    Context* context = engine_->context();

    // No code segment, no bindings: the component waits for input.
    EXPECT_FALSE(engine_->ProcessKey(KeyEvent("`")));

    // With the code segment in place, the input-conditioned binding fires.
    context->set_input("nihao");
    Segment segment(0, 5);
    segment.status = Segment::kGuess;
    segment.tags.insert("abc");
    ASSERT_TRUE(context->composition().AddSegment(segment));

    context->Clear();
    context->set_input("ni");
    Segment short_code(0, 2);
    short_code.status = Segment::kGuess;
    short_code.tags.insert("abc");
    ASSERT_TRUE(context->composition().AddSegment(short_code));

    // The sent "{Up}" goes through the engine, which has no other processor, so
    // it lands in the commit history as an unhandled key.
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("Control+p")));
    EXPECT_FALSE(engine_->ProcessKey(KeyEvent("Control+q")));

    // A longer input no longer matches the pattern, so the binding is skipped.
    context->Clear();
    context->set_input("wanxiang");
    Segment long_code(0, 8);
    long_code.status = Segment::kGuess;
    long_code.tags.insert("abc");
    ASSERT_TRUE(context->composition().AddSegment(long_code));
    EXPECT_FALSE(engine_->ProcessKey(KeyEvent("Control+p")));

    // "b" sent from a binding lands as typed input, and does not fire the
    // binding that would send "c"; the same key from the user does.
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("Control+a")));
    EXPECT_EQ(context->commit_history().latest_text(), "b");
    const std::string history = CommitHistoryText(context->commit_history());
    EXPECT_EQ(history.find("[c]c"), std::string::npos) << history;
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("b")));
    EXPECT_EQ(context->commit_history().latest_text(), "c");

    // "{space}" is the space key. Sending its letters instead would leave "e"
    // in the history.
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("Control+s")));
    EXPECT_EQ(context->commit_history().latest_text(), " ");

    // The option binding flips the switch, once per press. Rebuilding the menu
    // drops the segment, and this harness has no segmentor to make another, so
    // the test puts one back between presses the way an engine would.
    context->Clear();
    context->set_input("ni");
    ASSERT_TRUE(context->composition().AddSegment(short_code));
    EXPECT_FALSE(context->get_option("simplified"));
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("Control+t")));
    EXPECT_TRUE(context->get_option("simplified"));

    context->Clear();
    context->set_input("ni");
    ASSERT_TRUE(context->composition().AddSegment(short_code));
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("Control+t")));
    EXPECT_FALSE(context->get_option("simplified"));

    // A key named as its character reaches the binding the schema wrote that
    // way.
    context->Clear();
    context->set_input("ni");
    Segment again(0, 2);
    again.status = Segment::kGuess;
    again.tags.insert("abc");
    ASSERT_TRUE(context->composition().AddSegment(again));
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("`")));
}

TEST_F(SampleTest, ConfirmedPrefix) {
    // A schema-driven component loads through the process-wide host, whose
    // search path is the user's js directory, so put the shipped sample there.
    std::ifstream sample(kSampleDir / "js" / "confirmed_prefix.js");
    ASSERT_TRUE(sample);
    std::stringstream source;
    source << sample.rdbuf();
    WriteFile(
        std::filesystem::path(Service::instance().deployer().user_data_dir) /
            "js" / "confirmed_prefix.js",
        source.str());

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("schema/schema_id", "sample_prefix"));
    ASSERT_TRUE(config->SetInt("menu/page_size", 5));
    auto processors = New<ConfigList>();
    processors->Append(New<ConfigValue>("js_processor@confirmed_prefix"));
    ASSERT_TRUE(config->SetItem("engine/processors", processors));
    engine_->ApplySchema(engine_->schema());

    Context* context = engine_->context();

    // Nothing accepted yet: the component does nothing, and does not consume
    // the key it was offered.
    context->set_input("ab");
    Segment guess(0, 2);
    guess.status = Segment::kGuess;
    ASSERT_TRUE(context->composition().AddSegment(guess));
    EXPECT_FALSE(engine_->ProcessKey(KeyEvent("space")));
    EXPECT_EQ(context->composition()[0].status, Segment::kGuess);

    // With an accepted prefix, a finishing key steps the confirmed segment
    // back; the key still reaches the processors after this one.
    context->composition().clear();
    Segment confirmed(0, 1);
    confirmed.status = Segment::kConfirmed;
    ASSERT_TRUE(context->composition().AddSegment(confirmed));
    Segment tail(1, 2);
    tail.status = Segment::kGuess;
    context->composition().push_back(tail);
    context->set_input("ab");

    EXPECT_FALSE(engine_->ProcessKey(KeyEvent("space")));
    EXPECT_EQ(context->composition()[0].status, Segment::kSelected);
    EXPECT_EQ(context->composition()[1].status, Segment::kGuess);

    // A key that does not finish the composition leaves the statuses alone.
    Segment again(0, 1);
    again.status = Segment::kConfirmed;
    context->composition().clear();
    ASSERT_TRUE(context->composition().AddSegment(again));
    EXPECT_FALSE(engine_->ProcessKey(KeyEvent("a")));
    EXPECT_EQ(context->composition()[0].status, Segment::kConfirmed);

    // Digits are commit keys only when the schema says so.
    EXPECT_FALSE(engine_->ProcessKey(KeyEvent("1")));
    EXPECT_EQ(context->composition()[0].status, Segment::kConfirmed);
    ASSERT_TRUE(
        config->SetItem("confirmed_prefix/digits", New<ConfigValue>(true)));
    JsProcessor digits(TicketFor("confirmed_prefix"), host_);
    EXPECT_EQ(digits.ProcessKeyEvent(KeyEvent("1")), kNoop);
    EXPECT_EQ(context->composition()[0].status, Segment::kSelected);

    // The switch the schema names gates it, and it is read at creation.
    Segment gated(0, 1);
    gated.status = Segment::kConfirmed;
    context->composition().clear();
    ASSERT_TRUE(context->composition().AddSegment(gated));
    ASSERT_TRUE(config->SetString("confirmed_prefix/option", "learn_sentence"));
    JsProcessor quiet(TicketFor("confirmed_prefix"), host_);
    EXPECT_EQ(quiet.ProcessKeyEvent(KeyEvent("space")), kNoop);
    EXPECT_EQ(context->composition()[0].status, Segment::kConfirmed);
    context->set_option("learn_sentence", true);
    EXPECT_EQ(quiet.ProcessKeyEvent(KeyEvent("space")), kNoop);
    EXPECT_EQ(context->composition()[0].status, Segment::kSelected);
}

TEST_F(SampleTest, F4Processor) {
    JsProcessor processor(TicketFor("f4_processor"), host_);
    Context* context = engine_->context();
    EXPECT_FALSE(context->get_option("simplified"));

    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("F4")), kAccepted);
    EXPECT_TRUE(context->get_option("simplified"));

    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("F4")), kAccepted);
    EXPECT_FALSE(context->get_option("simplified"));

    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("a")), kNoop);
}

TEST_F(SampleTest, SingleFileLayout) {
    host_->runtime()->SetSharedNamespace(
        host_->runtime()->EvaluateModule(kSampleDir / "rime.js"));

    JsTranslator translator(TicketFor("filestamp_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("filestamp", Segment(0, 9)));
    ASSERT_EQ(texts.size(), 1U);
    EXPECT_NE(texts[0].find("sample"), std::string::npos) << texts[0];
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
