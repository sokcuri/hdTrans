#include "core/pipeline/ruby_reading.h"

#include <string>
#include <string_view>

#include "hdtest.h"

namespace hdTrans::pipeline {

namespace {

using namespace std::string_view_literals;
using internal::ReadingOf;

struct Ruby {
    std::string_view base, reading, after;
};

struct Case {
    std::string_view in, want;
};

// Stand-ins for the dictionary: 囃 and 穿 inflect in the kana after them; 漢字 and 結果 are common words.
bool Inflects(const void*, std::string_view base, std::string_view) { return base == "囃" || base == "穿"; }
bool Spells(const void*, std::string_view base, std::string_view reading, std::string_view) { return base == "退" && reading == "ど"; }
bool Common(const void*, std::string_view base) { return base == "漢字" || base == "結果"; }

bool KanaAlone(const void*, std::string_view base, std::string_view, std::string_view) { return base == "翔"; }
bool Settles(void*, std::string_view base, std::string_view reading, std::string_view) { return base != "生物" || reading != "なまもの"; }
bool Ends(const void*, std::string_view before, std::string_view base) { return before.ends_with("漢") && base == "字"; }
RubyName Person(const void*, std::string_view, std::string_view kana) { return kana == "そら" || kana == "まこと" ? RubyName::Kana : RubyName::None; }
bool Named(const void*, std::string_view kanji) { return kanji == "田中"; }
bool Called(const void*, std::string_view before, std::string_view, std::string_view, std::string_view after) {
    return after.starts_with("くん") || before.ends_with("田中");
}

// The line under test.
std::string_view tested;
bool Repeats(void*, std::string_view base) { return tested.find(base) != tested.rfind(base); }

// The names read by their ruby, one after another.
void Name(void* context, std::string_view base, std::string_view reading) {
    if (context != nullptr) static_cast<std::string*>(context)->append(base).append("=").append(reading).append(";");
}

std::string Drop(std::string_view line, std::string* names = nullptr) {
    tested = line;
    return DropRubyReadings(line, {Inflects, Spells, Common, KanaAlone, Settles, Ends, Person, Named, Called, Repeats, Name, names});
}

}  // namespace

HD_TEST(pipeline_ruby_reading_of) {
    const Ruby readings[] = {
        {"躓"sv, "つまづ"sv, "いた"sv}, {"躓"sv, "つまず"sv, "いた"sv}, {"凪"sv, "な"sv, "いで"sv},
        {"摂"sv, "と"sv, "ったあと"sv}, {"脆"sv, "もろ"sv, "い"sv},      {"美"sv, "うつく"sv, "しかった"sv},
        {"触"sv, "さわ"sv, "れない"sv}, {"対"sv, "つい"sv, "の"sv},      {"学校"sv, "がっこう"sv, "へ"sv},
        {"一本"sv, "いっぽん"sv, ""sv}, {"鼻血"sv, "はなぢ"sv, ""sv},    {"春風"sv, "はるかぜ"sv, "が"sv},
        {"懊悩"sv, "おうのう"sv, ""sv}, {"上着"sv, "うわぎ"sv, "を"sv},  {"割安"sv, "わりやす"sv, "だ"sv},
        {"日々"sv, "ひび"sv, ""sv},     {"食べ物"sv, "たべもの"sv, ""sv}, {"割って"sv, "わって"sv, ""sv},
        {"大人"sv, "おとな"sv, ""sv},   {"流石"sv, "さすが"sv, "に"sv},  {"１文"sv, "いちもん"sv, ""sv},
        {"話"sv, "ばなし"sv, ""sv},      {"学"sv, "がっ"sv, "校"sv},
        {"鎌ケ谷"sv, "かまがや"sv, ""sv}, {"家中"sv, "うちじゅう"sv, ""sv},
    };
    for (const Ruby& r : readings) HD_CHECK_EQ(std::string(ReadingOf(r.base, r.reading, r.after) ? "" : r.base), std::string());
    const Ruby glosses[] = {
        {"現実"sv, "ここ"sv, "に"sv},   {"運命"sv, "さだめ"sv, "は"sv}, {"宇宙"sv, "そら"sv, "を"sv},
        {"他人"sv, "ひと"sv, "に"sv},   {"理由"sv, "わけ"sv, "を"sv},   {"本気"sv, "マジ"sv, "で"sv},
        {"夢"sv, "ここ"sv, "で"sv},     {"剣"sv, "ソード"sv, "を"sv},   {"以前"sv, "まえ"sv, "と"sv},
        {"現在"sv, "いま"sv, "を"sv},   {"魔法"sv, "マジック"sv, ""sv}, {"凪"sv, "ない"sv, "いで"sv},
        {"躓"sv, "つま"sv, "いた"sv},   {"漢字"sv, "real"sv, ""sv},     {"漢字"sv, "・・"sv, ""sv},
        {"ウイルス"sv, "てき"sv, ""sv}, {"かな"sv, "かな"sv, ""sv},     {"漢字"sv, ""sv, ""sv},
        {""sv, "かな"sv, ""sv},         {"癖"sv, "クセ"sv, ""sv},
    };
    for (const Ruby& r : glosses) HD_CHECK_EQ(std::string(ReadingOf(r.base, r.reading, r.after) ? r.base : ""), std::string());
}

HD_TEST(pipeline_drop_ruby_readings) {
    const Case cases[] = {
        // The markup with both texts stays over a word known by its kana alone; the other forms show one text.
        {"空を{rb}翔{/rb}{rt}と{/rt}ぶ。"sv, "空を{rb}翔{/rb}{rt}と{/rt}ぶ。"sv},
        {"空を[と]翔ぶ。"sv, "空を翔ぶ。"sv},
        {"石に{rb}躓{/rb}{rt}つまづ{/rt}いた。"sv, "石に躓いた。"sv},
        {"早く{rb}退{/rb}{rt}ど{/rt}け。"sv, "早く退け。"sv},
        {"早く{rb}退{/rb}{rt}の{/rt}け。"sv, "早く{rb}退{/rb}{rt}の{/rt}け。"sv},
        {"石に<R つまづ>躓</R>いた。"sv, "石に躓いた。"sv},
        {"石に[つまづ]躓いた。"sv, "石に躓いた。"sv},
        {"{rb}囚{/rb}{rt}とら{/rt}われた"sv, "囚われた"sv},
        {"子を[や]殺る"sv, "子を殺る"sv},
        // 囃 has no kun reading before い; the kun readings of 穿 are others.
        {"{rb}囃{/rb}{rt}もてはや{/rt}いて"sv, "囃いて"sv},
        {"{rb}穿{/rb}{rt}つらぬ{/rt}いた"sv, "{rb}穿{/rb}{rt}つらぬ{/rt}いた"sv},
        {"{rb}彩乃{/rb}{rt}あやの{/rt}が"sv, "彩乃が"sv},
        {"{rb}学{/rb}{rt}がっ{/rt}{rb}校{/rb}{rt}こう{/rt}"sv, "学校"sv},
        {"{rb}絶対{/rb}{rt}・・{/rt}に"sv, "絶対に"sv},
        // A gloss, other tags and broken markup stay.
        {"{rb}現実{/rb}{rt}ここ{/rt}に{k=-5.0}―{/k}"sv, "{rb}現実{/rb}{rt}ここ{/rt}に{k=-5.0}―{/k}"sv},
        {"<R ここ>現実</R>に"sv, "<R ここ>現実</R>に"sv},
        {"彼の[コレ]銃"sv, "彼の[コレ]銃"sv},
        {"{rb}漢字{/rb}だけ"sv, "{rb}漢字{/rb}だけ"sv},
        {"{rb}{/rb}{rt}かな{/rt}"sv, "{rb}{/rb}{rt}かな{/rt}"sv},
        {"配列[0]番"sv, "配列[0]番"sv},
        {"{rb"sv, "{rb"sv},
        {"["sv, "["sv},
        // At the start of a line a word may be a speaker label.
        {"[さくら]桜が咲く"sv, "[さくら]桜が咲く"sv},
        {"　[さくら]桜が咲く"sv, "　[さくら]桜が咲く"sv},
        {"庭の[さくら]桜が咲く"sv, "庭の桜が咲く"sv},
        {"[また]跨いだ"sv, "跨いだ"sv},
        // HTML ruby takes the form StripRuby reads.
        {"<ruby>漢<rt>かん</rt>字<rt>じ</rt></ruby>を"sv, "<ruby>漢字<rt>かんじ</rt></ruby>を"sv},
        {"<ruby class=\"a\">漢字<rt>かんじ</ruby>を"sv, "<ruby>漢字<rt>かんじ</rt></ruby>を"sv},
        {"<RUBY>漢字<RP>(</RP><RT>かんじ</RT><RP>)</RP></RUBY>"sv, "<ruby>漢字<rt>かんじ</rt></ruby>"sv},
        {"<ruby><b>漢字</b><rt>かんじ</rt></ruby>"sv, "<ruby><b>漢字</b><rt>かんじ</rt></ruby>"sv},
        {"<ruby>漢字</ruby>"sv, "<ruby>漢字</ruby>"sv},
        {"<ruby>漢字<rt>かんじ"sv, "<ruby>漢字<rt>かんじ"sv},
        {"a<b"sv, "a<b"sv},
        {"漢字（かんじ）と結果(まあまあ)"sv, "漢字と結果(まあまあ)"sv},
        {"姉（あね）"sv, "姉（あね）"sv},
        {"絶対《﹅﹅》に"sv, "絶対に"sv},
        {"《﹅﹅》《星読み》"sv, "《﹅﹅》《星読み》"sv},
    };
    for (const Case& c : cases) HD_CHECK_EQ(Drop(c.in), std::string(c.want));
}

HD_TEST(pipeline_ruby_the_dictionary_cannot_follow) {
    const Case cases[] = {
        {"{rb}生物{/rb}{rt}なまもの{/rt}だ"sv, "{rb}生物{/rb}{rt}なまもの{/rt}だ"sv},
        {"{rb}生物{/rb}{rt}せいぶつ{/rt}だ"sv, "生物だ"sv},
        // The ruby over the end of a longer word.
        {"漢{rb}字{/rb}{rt}じ{/rt}を"sv, "漢字を"sv},
        {"漢[じ]字を"sv, "漢字を"sv},
        {"文[じ]字を"sv, "文[じ]字を"sv},
        // A value after kanji, katakana or kana that the base does not go on from.
        {"番号[に]二階"sv, "番号[に]二階"sv},
        {"答え[あ]青い鳥"sv, "答え[あ]青い鳥"sv},
        {"答え[あお]青い鳥"sv, "答え青い鳥"sv},
    };
    for (const Case& c : cases) HD_CHECK_EQ(Drop(c.in), std::string(c.want));
}

HD_TEST(pipeline_ruby_names) {
    struct Named {
        std::string_view in, want, names;
    };
    const Named cases[] = {
        {"{rb}空{/rb}{rt}そら{/rt}くんが"sv, "空くんが"sv, "空=そら;"sv},
        {"田中[まこと]誠だ"sv, "田中誠だ"sv, "誠=まこと;"sv},
        {"{rb}空{/rb}{rt}そら{/rt}が"sv, "空が"sv, ""sv},
        // A name after a surname only by hiragana.
        {"田中{rb}誠{/rb}{rt}マコト{/rt}だ"sv, "田中{rb}誠{/rb}{rt}マコト{/rt}だ"sv, ""sv},
        // Alone on its line, in the form the names read.
        {"{rb}空{/rb}{rt}そら{/rt}"sv, "｜空《そら》"sv, ""sv},
        // Twice in a line it may be the word.
        {"{rb}空{/rb}{rt}そら{/rt}くんと空"sv, "空くんと空"sv, ""sv},
    };
    for (const Named& c : cases) {
        std::string names;
        HD_CHECK_EQ(Drop(c.in, &names), std::string(c.want));
        HD_CHECK_EQ(names, std::string(c.names));
    }
}

HD_TEST(pipeline_okurigana_of) {
    HD_CHECK(internal::OkuriganaOf("笑", "わら", "う"));
    HD_CHECK(internal::OkuriganaOf("降", "くだ", "した"));
    HD_CHECK(!internal::OkuriganaOf("方", "かた", "が"));
}

HD_TEST(pipeline_okurigana_after) {
    using internal::Okurigana;
    using internal::OkuriganaAfter;
    struct After {
        Ruby ruby;
        Okurigana want;
    };
    const After cases[] = {
        {{"離"sv, "はな"sv, "さんか"sv}, Okurigana::Verb},
        {{"帰"sv, "かえ"sv, "っちゃった"sv}, Okurigana::Verb},
        {{"仕舞"sv, "しま"sv, "った"sv}, Okurigana::Verb},
        // The last kanji of a compound may be voiced (つく づく).
        {{"気付"sv, "きづ"sv, "くんだ"sv}, Okurigana::Verb},
        {{"高"sv, "たか"sv, "さまで"sv}, Okurigana::Adjective},
        {{"愛"sv, "あい"sv, "した"sv}, Okurigana::Suru},
        {{"成功"sv, "せいこう"sv, "した"sv}, Okurigana::Suru},
        {{"愛"sv, "あい"sv, "が"sv}, Okurigana::None},
        {{"二刃"sv, "ふたば"sv, "ちゃん"sv}, Okurigana::None},
        {{"方"sv, "かた"sv, "が"sv}, Okurigana::None},
        {{"離"sv, "はなし"sv, "さん"sv}, Okurigana::None},
        {{"離"sv, "はな"sv, ""sv}, Okurigana::None},
        {{"離れ"sv, "はなれ"sv, "た"sv}, Okurigana::None},
        {{""sv, "はな"sv, "す"sv}, Okurigana::None},
    };
    for (const After& c : cases) HD_CHECK(OkuriganaAfter(c.ruby.base, c.ruby.reading, c.ruby.after) == c.want);
}

HD_TEST(pipeline_has_ruby_markup) {
    for (const std::string_view line : {"｜空《そら》"sv, "{rb}空{/rb}"sv, "<ruby>空"sv, "[そら]空"sv, "空（そら）"sv, "空(そら)"sv}) {
        HD_CHECK(HasRubyMarkup(line));
    }
    HD_CHECK(!HasRubyMarkup("空が青い。"));
    HD_CHECK(!HasRubyMarkup(""));
}

HD_TEST(pipeline_on_reading_of) {
    HD_CHECK(internal::OnReadingOf("学校", "がっこう"));
    HD_CHECK(!internal::OnReadingOf("生物", "なまもの"));
}

}  // namespace hdTrans::pipeline
