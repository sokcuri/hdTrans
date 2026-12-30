#include <chrono>
#include <vector>

#include "core/output/compose.h"
#include "core/output/text.h"
#include "core/text/utf8.h"
#include "core/tokenizer/token.h"
#include "hdtest.h"

using namespace hdTrans;
using namespace hdTrans::output;

namespace {

struct Word {
    const char* surface;
    const char* code;
    const char* tags;
    const char* target;
    const char* ending = "";
    const char* firstTarget = nullptr;
    const char* appended = "";
    const char* endingCode = "500";
    int detailKind = -1;
    bool emptied = false;  // an ending that a rewrite left empty
};

struct CompositionCase {
    std::vector<Word> words;
    std::vector<int> ends;
    const char* expected;
};

void CheckComposition(const CompositionCase& c, bool literal = false, bool cleanup = false) {
    std::vector<TokenText> tokens = {
        {tokenizer::kTypeJapanese, 0, "", ""},
        {tokenizer::kTypeSentenceEnd, 0, ".", ""},
        {tokenizer::kTypeTruncated, 0, "", ""},
    };
    std::vector<ResolvedItem> items;
    for (const Word& word : c.words) {
        ResolvedItem item;
        item.offset = static_cast<int>(tokens[0].text.size());
        item.surface = word.surface;
        item.length = static_cast<int>(item.surface.size());
        item.selected = 0;
        item.first = item.entry = {word.code, word.tags, word.target};
        if (word.firstTarget != nullptr) {
            item.selected = 1;
            item.first.text = word.firstTarget;
        }
        if (*word.ending != '\0' || word.emptied) {
            item.directIndex = 0;
            item.ending = {word.endingCode, "", word.ending};
        }
        item.appended = word.appended;
        item.detailKind = word.detailKind;
        tokens[0].text += item.surface;
        items.push_back(std::move(item));
    }
    Nodes nodes;
    BuildItems(items, tokens, nodes);
    HD_CHECK_EQ(nodes.size(), c.ends.size());
    for (size_t i = 0; i < nodes.size() && i < c.ends.size(); ++i) HD_CHECK_EQ(nodes[i], c.ends[i]);
    Composer composer;
    Families families;
    Settings settings;
    settings.text = true;
    settings.literal = literal;
    settings.cleanup = cleanup;
    Pieces result;
    composer.Compose(items, tokens, 0, 1, {}, settings, families, result);
    HD_CHECK_EQ(String(result), c.expected);
}

}  // namespace

HD_TEST(compose_synthetic_causative_potential) {
    for (const bool potential : {false, true}) {
        for (const bool negative : {false, true}) {
            std::vector<TokenText> tokens = {
                {tokenizer::kTypeJapanese, 0, "続けさせられる", ""},
                {tokenizer::kTypeSentenceEnd, 0, ".", ""},
                {tokenizer::kTypeTruncated, 0, "", ""},
            };
            ResolvedItem item;
            item.surface = "続け";
            item.length = static_cast<int>(tokens[0].text.size());
            item.selected = 0;
            item.first = item.entry = {"437", "", "계속&AV@"};
            item.detailClass = DetailClass::Yougo;
            item.detailRecord = 5;
            item.causativePotential = potential;
            item.directIndex = 0;
            item.ending = {"500", "", negative ? "1지 않는다" : "4다"};
            item.endingSurface = negative ? "ない" : "V";
            std::vector<ResolvedItem> items = {item};
            Nodes nodes;
            BuildItems(items, tokens, nodes);
            Composer composer;
            Families families;
            Settings settings;
            settings.text = true;
            Pieces result;
            composer.Compose(items, tokens, 0, 1, {}, settings, families, result);
            const char* expected = potential ? (negative ? "계속하게 할 수 없다." : "계속하게 할 수 있다.")
                                             : (negative ? "계속하게 되지 않는다." : "계속하게 된다.");
            HD_CHECK_EQ(String(result), expected);
        }
    }
}

HD_TEST(compose_prefix_run_boundaries) {
    const CompositionCase cases[] = {
        {{{"金", "110", "Z6Z7J5Mo", "금", "", "김"}, {"と", "201", "J1", "(와)과"},
          {"銀", "110", "MoZ6", "은"}, {"がある", "428", "TuPjVaMa", "(이)가 &HN@", "4다"}},
         {2, 3, 4}, "금과 은이 있다."},
        {{{"金", "110", "Z6Z7J5Mo", "금"}, {"も", "200", "", "도"},
          {"銀", "110", "MoZ6", "은"}},
         {2, 3}, "금도 은."},
        {{{"金", "110", "Z6Z7J5Mo", "금"}, {"落ちた", "427", "", "떨어&AL@", "5다"}},
         {1, 2}, "금 떨어졌다."},
        {{{"金", "110", "Z6Z7J5Mo", "금"}, {"貨", "110", "", "화"}},
         {2}, "금화."},
        {{{"非", "110", "Z6", "비"}, {"現実的な", "800", "", "현실적인"}},
         {2}, "비현실적인."},
        {{{"第", "110", "Z6Ha", "제"}, {"○", "600", "Nd", "○"},
          {"話", "110", "Ct", "화"}},
         {3}, "제○화."},
        {{{"新", "110", "Z6", "신"}, {"金", "110", "Z6Z7J5Mo", "금"},
          {"貨", "110", "", "화"}},
         {3}, "신금화."},
        {{{"金", "110", "Z6Z7J5Mo", "금"}, {"銀", "110", "MoZ6", "은"}},
         {2}, "금은."},
        {{{"金", "110", "Z6Z7J5Mo", "금"}, {"色", "110", "Z7", "색"},
          {"の", "200", "", "의"}, {"箱", "110", "", "상자"}},
         {3, 4}, "금색의 상자."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

HD_TEST(compose_adverb_omitted_particle_spacing) {
    const CompositionCase cases[] = {
        {{{"彼", "120", "", "그"}, {"は", "200", "", "(은)는"},
          {"げんなり", "300", "", "맥없이"}, {"と", "200", "", "", "", "(와)과"},
          {"座った", "418", "", "&FI@", "5다"}},
         {2, 4, 5}, "그는 맥없이 앉았다."},
        {{{"血", "110", "", "피"}, {"が", "211", "", "(이)가"},
          {"ボタッボタ", "301", "", "뚝뚝"}, {"と", "200", "", "", "", "(와)과"},
          {"落ちた", "427", "", "떨어&AL@", "5다"}},
         {2, 4, 5}, "피가 뚝뚝 떨어졌다."},
        {{{"しっかり", "300", "", "똑바로"}, {"と", "200", "", "", "", "(와)과"},
          {"座った", "418", "", "&FI@", "5다"}},
         {2, 3}, "똑바로 앉았다."},
        {{{"いつ", "300", "", "언제"}, {"まで", "200", "", "까지"},
          {"座った", "418", "", "&FI@", "5다"}},
         {2, 3}, "언제까지 앉았다."},
        {{{"げんなり", "300", "", "맥없이"}, {"と", "200", "", "", "", "(와)과"}},
         {2}, "맥없이."},
        {{{"げんなり", "300", "", "맥없이"}, {"と", "200", "", "", "", "(와)과"},
          {"、", "600", "", ","}, {"座った", "418", "", "&FI@", "5다"}},
         {2, 3, 4}, "맥없이, 앉았다."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

HD_TEST(compose_place_noun_after_dropped_no) {
    const CompositionCase cases[] = {
        {{{"店", "110", "", "가게"}, {"の", "230", "", ""}, {"中", "110", "", "안"}},
         {2, 3}, "가게 안."},
        {{{"箱", "110", "", "상자"}, {"の", "230", "", ""}, {"上", "110", "", "위"}},
         {2, 3}, "상자 위."},
        {{{"三日", "110", "", "3일"}, {"の", "230", "", ""}, {"間", "110", "Ct", "간"}},
         {2, 3}, "3일간."},
        {{{"金", "110", "", "금"}, {"の", "230", "", ""}, {"貨", "110", "", "화"}},
         {2, 3}, "금화."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

// A run of single unread hiragana ends before a katakana word glued to it: the run is kept for its
// sound (ぬこぬこブラボー), but not after a katakana word that ends in ッ (ヤッちまう).
HD_TEST(compose_unread_run_before_katakana) {
    const auto dropped = [](std::string_view s) {
        std::string out;
        for (size_t i = 0; i < s.size();) {
            const auto r = text::DecodeRune(s.substr(i));
            text::AppendRune(out, r.cp + kDropShift);
            i += r.size;
        }
        return out;
    };
    CheckComposition({{{"ぬ", "110", "Nm", ""}, {"こ", "110", "Nm", ""}, {"ぬ", "110", "Nm", ""}, {"こ", "110", "Nm", ""},
                       {"ブラボー", "110", "", "브라보"}},
                      {4, 5},
                      (dropped("ぬこぬこ") + " 브라보.").c_str()});
    CheckComposition({{{"ヤッ", "110", "", "얏"}, {"ち", "110", "Nm", ""}, {"ま", "110", "Nm", ""}, {"う", "110", "Nm", ""},
                       {"コラ", "110", "", "코라"}},
                      {4, 5},
                      "얏코라."});
}

HD_TEST(compose_untranslated_honorific_spacing) {
    const CompositionCase cases[] = {
        {{{"魔王", "110", "", "마왕"}, {"ちゃん", "110", "", ""}, {"の", "200", "", "의"},
          {"本", "110", "", "책"}},
         {1, 3, 4}, "마왕의 책."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

HD_TEST(compose_sentence_token_ranges) {
    std::vector<TokenText> tokens(12000);
    for (TokenText& token : tokens) {
        token.type = tokenizer::kTypeAlpha;
        token.text = "text";
    }
    Composer composer;
    Families families;
    Settings settings;
    settings.text = true;
    std::vector<ResolvedItem> items;
    Pieces result;
    const auto start = std::chrono::steady_clock::now();
    for (int first = 0; first < static_cast<int>(tokens.size()); first += 3) {
        Pieces sentence;
        composer.Compose(items, tokens, first, first + 2, {}, settings, families, sentence);
        HD_CHECK_EQ(String(sentence), "texttexttext");
        Append(result, sentence);
    }
    HD_CHECK_EQ(String(result).size(), std::size_t{48000});
    for (const TokenText& token : tokens) HD_CHECK_EQ(token.text, "text");
    std::printf("compose 4000 sentences: %.3f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

// A number or a Latin letter joins the noun written straight after it in the source; a label
// (a reply number, a time, a four-digit number before kanji, a Latin word) and a verbal noun
// that is the predicate stand apart; an abbreviation stands apart from a verbal noun too.
HD_TEST(compose_number_before_noun) {
    const CompositionCase cases[] = {
        {{{"1", "110", "Nd", "1"}, {"レベル", "110", "", "레벨"}}, {1, 2}, "1레벨."},
        {{{"22", "110", "Nd", "22"}, {"コンボ", "110", "", "콤보"}}, {1, 2}, "22콤보."},
        {{{"ステージ", "110", "", "스테이지"}, {"3", "110", "Nd", "3"}, {"ボス戦", "110", "", "보스전"}}, {1, 2, 3}, "스테이지 3 보스전."},
        {{{"Lv.10", "110", "", "Lv.10"}, {"スキル", "110", "", "스킬"}}, {1, 2}, "Lv.10 스킬."},
        {{{"ロウリア", "110", "", "로우리아"}, {"34", "110", "Nd", "34"}, {"世", "110", "", "세"}}, {1, 3}, "로우리아 34세."},
        {{{"ATB", "110", "", "ATB"}, {"ゲージ", "110", "", "게이지"}}, {1, 2}, "ATB 게이지."},
        {{{"A", "110", "", "A"}, {"ランク", "110", "", "랭크"}}, {1, 2}, "A랭크."},
        {{{"SS", "110", "", "SS"}, {"ランク", "110", "", "랭크"}}, {1, 2}, "SS랭크."},
        {{{"3", "110", "Nd", "3"}, {"学期", "110", "", "학기"}}, {1, 2}, "3학기."},
        {{{"第五", "110", "", "제5"}, {"戦隊", "110", "", "전대"}}, {1, 2}, "제5전대."},
        {{{"2026", "110", "Nd", "2026"}, {"特別", "110", "", "특별"}}, {1, 2}, "2026 특별."},
        {{{"2300", "110", "Nd", "2300"}, {"提督", "110", "", "제독"}}, {1, 2}, "2300 제독."},
        {{{"≫372", "110", "Nd", "≫372"}, {"過疎", "110", "", "과소"}}, {1, 2}, "≫372 과소."},
        {{{"23：40", "110", "Nd", "23：40"}, {"追記", "110", "", "추기"}}, {1, 2}, "23：40 추기."},
        {{{"Bismarck", "110", "", "Bismarck"}, {"追撃戦", "110", "", "추격전"}}, {1, 2}, "Bismarck 추격전."},
        {{{"Iowa", "110", "", "Iowa"}, {"級", "110", "CtZ7", "급"}}, {2}, "Iowa급."},
        {{{"Java", "110", "", "Java"}, {"風", "110", "", "풍"}}, {2}, "Java풍."},
        {{{"10cm", "110", "", "10cm"}, {"砲", "110", "", "포"}}, {2}, "10cm포."},
        {{{"1000", "110", "Nd", "1000"}, {"G", "110", "", "G"}}, {1, 2}, "1000G."},
        {{{"キハ", "110", "", "키하"}, {"208", "110", "Nd", "208"}, {"車両", "110", "", "차량"}}, {1, 2, 3}, "키하 208 차량."},
        {{{"9", "110", "Nd", "9"}, {"米国", "130", "", "미국"}}, {1, 2}, "9미국."},
        {{{"1", "110", "Nd", "1"}, {"回復", "110", "Hd", "회복"}}, {1, 2}, "1 회복."},
        {{{"SP", "110", "", "SP"}, {"消費", "110", "Hd", "소비"}}, {1, 2}, "SP 소비."},
        {{{"Lv2", "110", "", "Lv2"}, {"スキル", "110", "", "스킬"}}, {1, 2}, "Lv2 스킬."},
        {{{"改二", "110", "", "개2"}, {"改装", "110", "", "개장"}}, {1, 2}, "개2개장."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

HD_TEST(compose_native_counts) {
    const CompositionCase cases[] = {
        {{{"三", "110", "NjNd", "3"}, {"匹", "110", "Ct", "마리"}}, {2}, "세 마리."},
        {{{"何回", "110", "", "몇회"}}, {1}, "몇 번."},
        {{{"三", "110", "NjNd", "3"}, {"回", "110", "Ct", "회"}}, {2}, "세 번."},
        // One in an ordinal is 첫, counted with 번.
        {{{"一", "110", "NjNd", "1"}, {"回", "110", "Ct", "회"}, {"目", "110", "Ct", "째"}}, {3}, "첫 번째."},
        {{{"一", "110", "NjNd", "1"}, {"匹", "110", "Ct", "마리"}, {"目", "110", "Ct", "째"}}, {3}, "첫 번째."},
        {{{"1番目", "110", "Ct", "1번째"}}, {1}, "1번째."},
        {{{"3", "110", "Nd", "3"}, {"回", "110", "Ct", "회"}}, {2}, "3회."},
        {{{"7", "110", "Nd", "7"}, {"枚", "110", "Ct", "장"}}, {2}, "7장."},
        {{{"二", "110", "NjNd", "2"}, {"匹", "110", "Ct", "마리"}, {"目", "110", "Ct", "째"}}, {3}, "두 마리째."},
        // A count the dictionary reads apart from its counter: 첫 번 in an ordinal, people
        // with 번, the first day 첫날; outside an ordinal it stays.
        {{{"一度", "110", "Ct", "한 번"}, {"目", "110", "", "째"}}, {2}, "첫 번째."},
        {{{"一枚", "110", "", "한 장"}, {"目", "110", "Ct", "째"}}, {2}, "첫 번째."},
        {{{"二人", "110", "", "두 사람"}, {"目", "110", "Ct", "째"}}, {2}, "두 번째."},
        {{{"一日", "110", "", "하루"}, {"目", "110", "Ct", "째"}}, {2}, "첫날."},
        // One period is the first of that period; one of things is 첫 번째.
        {{{"一ヶ月", "110", "", "한 달"}, {"目", "110", "Ct", "째"}}, {2}, "첫 달."},
        {{{"二ヶ月", "110", "", "두 달"}, {"目", "110", "Ct", "째"}}, {2}, "두 달째."},
        {{{"一発", "110", "", "한 방"}, {"目", "110", "Ct", "째"}}, {2}, "첫 번째."},
        {{{"一枚", "110", "", "한 장"}, {"の", "200", "", "의"}}, {2}, "한 장의."},
        {{{"一日", "110", "", "하루"}}, {1}, "하루."},
        // 体 after a kanji numeral counts with native numerals (NUM-30).
        {{{"八", "110", "NjNd", "8"}, {"体", "110", "Ct", "구"}}, {2}, "여덟 구."},
        {{{"数", "110", "NjNd", "몇"}, {"体", "110", "Ct", "구"}}, {2}, "몇 구."},
        {{{"二十", "110", "NjNd", "20"}, {"匹", "110", "Ct", "마리"}}, {2}, "20마리."},
        // A number written in Hangul stands apart from its counter; 万 after digits joins them.
        {{{"百", "110", "OnNj", "백"}, {"回", "110", "Ct", "번"}}, {2}, "백 번."},
        {{{"千", "110", "OnNj", "천"}, {"人", "110", "Ct", "명"}}, {2}, "천 명."},
        {{{"3", "110", "Nd", "3"}, {"万", "110", "OnNj", "만"}, {"円", "110", "Ct", "엔"}}, {3}, "3만엔."},
        // An Arabic 1 in an idiom of counting reads 한 (NUM-5).
        {{{"1", "110", "Nd", "1"}, {"人", "110", "Ct", "명"}, {"残らず", "310", "", "남김없이"}}, {2, 3}, "한 명 남김없이."},
        {{{"1つ", "110", "", "1개"}, {"残らず", "310", "", "남김없이"}}, {1, 2}, "하나 남김없이."},
        // A word of an Arabic 1 and its counter counts in digits in an ordinal.
        {{{"1杯", "110", "", "한잔"}, {"目", "110", "Ct", "째"}}, {2}, "1잔째."},
        {{{"年", "110", "Ct", "년"}, {"に", "200", "", "에"}, {"1", "110", "Nd", "1"}, {"度", "110", "Ct", "번"}}, {2, 4}, "년에 한 번."},
        {{{"1", "110", "Nd", "1"}, {"人", "110", "Ct", "명"}}, {2}, "1명."},
        // Korean written after a count stays after the count as written (もう一匹 한 마리 더).
        {{{"一匹", "110", "", "한마리", "", nullptr, " 더"}}, {1}, "한 마리 더."},
        {{{"三", "110", "NjNd", "3"}, {"匹", "110", "Ct", "마리", "", nullptr, " 더"}}, {2}, "세 마리 더."},
        {{{"1", "110", "Nd", "1"}, {"錠", "110", "Ct", "정", "", nullptr, " 더"}}, {2}, "1정 더."},
    };
    for (const auto& c : cases) CheckComposition(c, true);
}

// The ordinal prefix 제 at the end of a token is written with the number that starts the next one.
HD_TEST(compose_ordinal_prefix_before_number_token) {
    std::vector<TokenText> tokens = {
        {tokenizer::kTypeJapanese, 0, "序章第", ""},
        {tokenizer::kTypeJapanese, 0, "2話", ""},
        {tokenizer::kTypeSentenceEnd, 0, ".", ""},
        {tokenizer::kTypeTruncated, 0, "", ""},
    };
    struct Placed {
        int token, offset;
        const char *surface, *code, *tags, *target;
    };
    const Placed placed[] = {
        {0, 0, "序章", "110", "", "서장"},
        {0, 6, "第", "110", "Z6Ha", "제"},
        {1, 0, "2", "600", "Nd", "2"},
        {1, 1, "話", "110", "Ct", "화"},
    };
    std::vector<ResolvedItem> items;
    for (const Placed& p : placed) {
        ResolvedItem item;
        item.tokenIndex = p.token;
        item.offset = p.offset;
        item.surface = p.surface;
        item.length = static_cast<int>(item.surface.size());
        item.selected = 0;
        item.first = item.entry = {p.code, p.tags, p.target};
        items.push_back(std::move(item));
    }
    Nodes nodes;
    BuildItems(items, tokens, nodes);
    Composer composer;
    Families families;
    Settings settings;
    settings.text = true;
    Pieces result;
    composer.Compose(items, tokens, 0, 2, {}, settings, families, result);
    HD_CHECK_EQ(String(result), "서장 제2화.");
}

// A particle that starts a Japanese token joins a Latin word or a number before it across a
// space of the source; a noun after the space stays apart.
HD_TEST(compose_particle_joins_latin_word_across_space) {
    struct Case {
        const char* word;
        int wordType;
        const char *surface, *code, *target;
        const char* expected;
    };
    const Case cases[] = {
        {"wiki", tokenizer::kTypeAlpha, "の", "211", "의", "wiki의."},
        {"API", tokenizer::kTypeAlpha, "です", "200", "입니다", "API입니다."},
        {"3", tokenizer::kTypeNumber, "も", "200", "도", "3도."},
        {"wiki", tokenizer::kTypeAlpha, "記事", "110", "기사", "wiki 기사."},
    };
    for (const Case& c : cases) {
        std::vector<TokenText> tokens = {
            {c.wordType, 0, c.word, ""},
            {tokenizer::kTypeAsciiSpace, 0, " ", ""},
            {tokenizer::kTypeJapanese, 0, c.surface, ""},
            {tokenizer::kTypeSentenceEnd, 0, ".", ""},
            {tokenizer::kTypeTruncated, 0, "", ""},
        };
        std::vector<ResolvedItem> items(2);
        items[0].tokenIndex = 0;
        items[0].surface = c.word;
        items[0].first = items[0].entry = {"110", "Nm", c.word};
        items[1].tokenIndex = 2;
        items[1].surface = c.surface;
        items[1].first = items[1].entry = {c.code, "", c.target};
        for (ResolvedItem& item : items) {
            item.length = static_cast<int>(item.surface.size());
            item.selected = 0;
        }
        Nodes nodes;
        BuildItems(items, tokens, nodes);
        Composer composer;
        Families families;
        Settings settings;
        settings.text = true;
        Pieces result;
        composer.Compose(items, tokens, 0, 3, {}, settings, families, result);
        HD_CHECK_EQ(String(result), c.expected);
    }
}

// A katakana verbal noun joins the される after it when 되다 follows it in the Korean.
HD_TEST(compose_verbal_noun_passive) {
    const CompositionCase cases[] = {
        {{{"マージ", "110", "", "머지"}, {"され", "427", "", "&C6@", "5다"}}, {1, 2}, "머지되었다."},
        {{{"マージ", "110", "", "머지"}, {"し", "427", "", "&AV@", "5다"}}, {1, 2}, "머지했다."},
        {{{"幽閉", "110", "", "유폐"}, {"され", "427", "", "&C6@", "5다"}}, {1, 2}, "유폐되었다."},
        // A kanji doubled with 々 is not a する noun.
        {{{"色々", "110", "", "여러 가지"}, {"され", "427", "", "&C6@", "5다"}}, {1, 2}, "여러 가지 되었다."},
        {{{"色々", "110", "", "여러 가지"}, {"し", "427", "", "&AV@", "5다"}}, {1, 2}, "여러 가지 했다."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

// A noun written as a 하다 verb made a noun is that verb before a する read 하다: 하기 goes
// and the noun joins the する. Elsewhere, and for 하기 itself and a noun in 期, it stays.
HD_TEST(compose_hada_noun_before_suru) {
    const CompositionCase cases[] = {
        {{{"抜錨", "110", "Hd", "출항하기"}, {"し", "427", "", "&AV@", "7니다"}}, {1, 2}, "출항합니다."},
        {{{"職探し", "110", "", "직장 구하기"}, {"する", "427", "", "&AV@", "4다"}}, {1, 2}, "직장 구한다."},
        {{{"長風呂", "110", "", "오래 목욕하기"}, {"し", "427", "", "&AV@", "5다"}}, {1, 2}, "오래 목욕했다."},
        {{{"遣り直し", "110", "", "다시 고쳐 하기"}, {"し", "427", "", "&AV@", "5다"}}, {1, 2}, "다시 고쳐 했다."},
        {{{"職探し", "110", "", "직장 구하기"}, {"を", "211", "", "(을)를"}, {"する", "427", "", "&AV@", "4다"}},
         {2, 3}, "직장 구하기를 한다."},
        {{{"抜錨", "110", "Hd", "출항하기"}, {"の", "230", "", "의"}, {"時間", "110", "", "시간"}}, {2, 3},
         "출항하기의 시간."},
        {{{"夏期", "110", "", "하기"}, {"し", "427", "", "&AV@", "5다"}}, {1, 2}, "하기했다."},
        {{{"氷河期", "110", "", "빙하기"}, {"し", "427", "", "&AV@", "5다"}}, {1, 2}, "빙하기했다."},
        {{{"矢作", "130", "", "야하기"}, {"し", "427", "", "&AV@", "5다"}}, {1, 2}, "야하기했다."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

// The copula verb after a noun (でござ &Ac@) takes 에 before 요 and its stem alone before 군, as
// the copula after a noun does (학생이에요, 저예요, 학생이군).
HD_TEST(compose_copula_verb_forms) {
    const CompositionCase cases[] = {
        {{{"学生", "110", "", "학생"}, {"でござ", "4U8", "PjTu", "&Ac@", "6요"}}, {1, 2}, "학생이에요."},
        {{{"私", "120", "", "저"}, {"でござ", "4U8", "PjTu", "&Ac@", "6요"}}, {1, 2}, "저예요."},
        {{{"学生", "110", "", "학생"}, {"でござ", "4U8", "PjTu", "&Ac@", "0군"}}, {1, 2}, "학생이군."},
        {{{"学生", "110", "", "학생"}, {"でござ", "4U8", "PjTu", "&Ac@", "7니다"}}, {1, 2}, "학생입니다."},
        {{{"学生", "110", "", "학생"}, {"でござ", "4U8", "PjTu", "&Ac@", "5습니다"}}, {1, 2}, "학생이었습니다."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

// 아니다 takes 라 before the quoting endings (아니라고, 아니라는, 아니라면); other adjectives keep 다.
HD_TEST(compose_ani_quoting_form) {
    const CompositionCase cases[] = {
        {{{"違", "700", "", "아$A3@", "1다고"}}, {1}, "아니라고."},
        {{{"違", "700", "", "아$A3@", "1다는"}}, {1}, "아니라는."},
        {{{"違", "700", "", "아$A3@", "1다면"}}, {1}, "아니라면."},
        {{{"違", "700", "", "아$A3@", "1다"}}, {1}, "아니다."},
        {{{"違", "700", "", "기$A3@", "1다고"}}, {1}, "기니다고."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

// A word whose source ends in the comma of its token (おり、, として、) keeps that comma (spec GRM-3514); a
// comma item and a blank word write none of their own.
HD_TEST(compose_word_keeps_its_comma) {
    const CompositionCase cases[] = {
        {{{"養", "410", "", "부양&AV@", "1고"}, {"おり、", "417", "", "&HN@", "6"}, {"俺", "120", "", "나"}},
         {1, 2, 3}, "부양하고 있어, 나."},
        {{{"措置", "110", "", "조치"}, {"として、", "200", "", "(으)로서"}, {"電流", "110", "", "전류"}}, {2, 3},
         "조치로서, 전류."},
        {{{"措置", "110", "", "조치"}, {"、", "600", "", ","}, {"電流", "110", "", "전류"}}, {1, 2, 3}, "조치, 전류."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

// The auxiliary 버리다 (gram Ds) joins the 아/어 form before it; the main verb stays apart.
HD_TEST(compose_auxiliary_beorida_join) {
    const CompositionCase cases[] = {
        {{{"食べ", "410", "", "&HU@", "6"}, {"しま", "410", "DuDs", "버&AA@", "5다"}}, {1, 2}, "먹어버렸다."},
        {{{"食べ", "410", "", "&HU@", "6"}, {"捨て", "437", "", "버&AA@", "5다"}}, {1, 2}, "먹어 버렸다."},
        {{{"捨て", "437", "", "버&AA@", "6"}, {"捨て", "437", "", "버&AA@", "6"}}, {1, 2}, "버려 버려."},
    };
    for (const auto& c : cases) CheckComposition(c);
}

// A gloss that ends in a space joins what attaches to its last syllable, and keeps the
// space before a word.
// The いる after a state is written with it, whose own ending holds once a rewrite emptied that of いる; after an auxiliary that the verb
// before it writes, いる is a word.
HD_TEST(compose_iru_after_state) {
    const CompositionCase cases[] = {
        {{{"足り", "417", "Va", "충분&Mf@", "1고", nullptr, "", "571"}, {"い", "428", "DaVa", "&HN@", "1다"}}, {1, 2}, "충분하다."},
        {{{"足り", "417", "Va", "충분&Mf@", "1다고", nullptr, "", "571"}, {"い", "428", "DaVa", "", "", nullptr, "", "500", -1, true}}, {1, 2}, "충분하다고."},
        {{{"食べ", "417", "", "&HU@", "6", nullptr, "", "500", 10}, {"すぎ", "457", "Va", "지&A5@", "1고", nullptr, "", "571"}, {"い", "428", "DaVa", "&HN@", "1다"}},
         {1, 2, 3}, "너무 먹고 있다."},
    };
    for (const CompositionCase& c : cases) CheckComposition(c);
}

HD_TEST(compose_gloss_space_before_attached_word) {
    const CompositionCase cases[] = {
        {{{"家計消費支出", "110", "", "가계 소비 지출 "}, {"が", "211", "", "(이)가"},
          {"増えた", "427", "", "늘어&A5@", "5다"}},
         {2, 3}, "가계 소비 지출이 늘어났다."},
        {{{"あいおい", "110", "Hd", "백년 해로 "}, {"を", "211", "", "(을)를"}}, {2}, "백년 해로를."},
        {{{"あいおい", "110", "Hd", "백년 해로 "}, {"です", "200", "", "입니다"}}, {2}, "백년 해로입니다."},
        {{{"何名様", "110", "", "몇 분 "}, {"たち", "110", "Tu", "들"}}, {1, 2}, "몇 분들."},
        {{{"あいおい", "110", "Hd", "백년 해로 "}, {"する", "427", "", "&AV@", "5다"}}, {1, 2}, "백년 해로했다."},
        {{{"あいおい", "110", "Hd", "백년 해로 "}, {"生活", "110", "", "생활"}}, {1, 2}, "백년 해로 생활."},
        {{{"あいおい", "110", "Hd", "백년 해로 "}, {"の", "230", "", ""}, {"夫婦", "110", "", "부부"}},
         {2, 3}, "백년 해로 부부."},
        {{{"結婚", "110", "", "결혼"}, {"は", "200", "", " "}, {"夫婦", "110", "", "부부"}}, {2, 3}, "결혼 부부."},
    };
    for (const auto& c : cases) CheckComposition(c, false, true);
}

// An ellipsis or a mark of tone closes the word before it: the space the word was written
// with goes, but not one of the input or one after a sentence mark.
HD_TEST(compose_emit_closing_symbols) {
    struct Case {
        std::vector<TokenText> tokens;
        const char* expected;
    };
    const Case cases[] = {
        {{{tokenizer::kTypeJapanese, 0, "그건 ", ""}, {tokenizer::kTypeSymbol, 0, "……", ""}}, "그건……"},
        {{{tokenizer::kTypeJapanese, 0, "선배 ", ""}, {tokenizer::kTypeSymbol, 0, "♡", ""}}, "선배♡"},
        {{{tokenizer::kTypeJapanese, 0, "좀 더 ", ""}, {tokenizer::kTypeSymbol, 0, "♪", ""}}, "좀 더♪"},
        {{{tokenizer::kTypeJapanese, 0, "그건", ""}, {tokenizer::kTypeAsciiSpace, 0, " ", ""}, {tokenizer::kTypeSymbol, 0, "……", ""}},
         "그건 ……"},
        {{{tokenizer::kTypeJapanese, 0, "했다. ", ""}, {tokenizer::kTypeSymbol, 0, "……", ""}}, "했다. ……"},
        {{{tokenizer::kTypeJapanese, 0, "그건 ", ""}, {tokenizer::kTypeSymbol, 0, "※", ""}}, "그건 ※"},
    };
    Settings settings;
    for (const Case& c : cases) {
        Pieces out;
        EmitSynchronousOutput(c.tokens, 0, static_cast<int>(c.tokens.size()) - 1, settings, out);
        HD_CHECK_EQ(String(out), c.expected);
    }
}

// A number written with signs keeps the space written before it, also when a space after it is
// written into its token (레벨을 +1 한다); other ASCII symbols join the word before them.
HD_TEST(compose_emit_signed_number_space) {
    struct Case {
        std::vector<TokenText> tokens;
        const char* expected;
    };
    const Case cases[] = {
        {{{tokenizer::kTypeJapanese, 0, "레벨을 ", ""}, {tokenizer::kTypeAsciiSymbol, 0, "+1 ", ""}, {tokenizer::kTypeJapanese, 0, "한다", ""}},
         "레벨을 +1 한다"},
        {{{tokenizer::kTypeJapanese, 0, "확률은 ", ""}, {tokenizer::kTypeAsciiSymbol, 0, "50%", ""}}, "확률은 50%"},
        {{{tokenizer::kTypeJapanese, 0, "그건 ", ""}, {tokenizer::kTypeAsciiSymbol, 0, "#", ""}}, "그건#"},
    };
    Settings settings;
    for (const Case& c : cases) {
        Pieces out;
        EmitSynchronousOutput(c.tokens, 0, static_cast<int>(c.tokens.size()) - 1, settings, out);
        HD_CHECK_EQ(String(out), c.expected);
    }
}

// An opening bracket token other than 〔 (【 〈 《 ［ ‘ ｛) stands apart from a word, a word span or
// a comma before it, as a word does; 〔, ＜ and [, and an opening bracket after punctuation, an
// escape, a tag or another bracket, stay attached.
HD_TEST(compose_emit_opening_bracket_apart) {
    struct Case {
        std::vector<TokenText> tokens;
        const char* expected;
    };
    const Case cases[] = {
        {{{tokenizer::kTypeJapanese, 0, "그는 ", ""}, {tokenizer::kTypeBracket, 0, "【", ""}}, "그는 【"},
        {{{tokenizer::kTypeJapanese, 0, "대로", ""}, {tokenizer::kTypeBracket, 0, "【", ""}}, "대로 【"},
        {{{tokenizer::kTypeJapanese, 0, "그는,", ""}, {tokenizer::kTypeBracket, 0, "〈", ""}}, "그는, 〈"},
        {{{tokenizer::kTypeNumber, 0, "3", ""}, {tokenizer::kTypeBracket, 0, "《", ""}}, "3 《"},
        {{{tokenizer::kTypeAlpha, 0, "Part1", ""}, {tokenizer::kTypeBracket, 0, "［", ""}}, "Part1 ［"},
        {{{tokenizer::kTypeJapanese, 0, "그는", ""}, {tokenizer::kTypeAsciiSpace, 0, " ", ""}, {tokenizer::kTypeBracket, 0, "【", ""}},
         "그는 【"},
        {{{tokenizer::kTypeJapanese, 0, "그는 ", ""}, {tokenizer::kTypeBracket, 0, "〔", ""}}, "그는〔"},
        {{{tokenizer::kTypeJapanese, 0, "그는 ", ""}, {tokenizer::kTypeBracket, 0, "＜", ""}}, "그는＜"},
        {{{tokenizer::kTypeJapanese, 0, "그는 ", ""}, {tokenizer::kTypeBracket, 0, "】", ""}}, "그는】"},
        {{{tokenizer::kTypeJapanese, 0, "그는 ", ""}, {tokenizer::kTypeAsciiOpen, 0, "[", ""}}, "그는["},
        {{{tokenizer::kTypeJapanese, 0, "음", ""}, {tokenizer::kTypeSymbol, 0, "……", ""}, {tokenizer::kTypeBracket, 0, "【", ""}},
         "음……【"},
        {{{tokenizer::kTypeJapanese, 0, "「", ""}, {tokenizer::kTypeBracket, 0, "【", ""}}, "「【"},
        {{{tokenizer::kTypeBracket, 0, "【", ""}, {tokenizer::kTypeJapanese, 0, "감정", ""}, {tokenizer::kTypeBracket, 0, "】", ""},
          {tokenizer::kTypeBracket, 0, "【", ""}},
         "【감정】【"},
        {{{tokenizer::kTypeJapanese, 0, "그의", ""}, {tokenizer::kTypeBracket, 0, "‘", ""}}, "그의 ‘"},
        {{{tokenizer::kTypeJapanese, 0, "그는", ""}, {tokenizer::kTypeBracket, 0, "｛", ""}}, "그는 ｛"},
        {{{tokenizer::kTypeProtected, 1, "wiki", "wiki"}, {tokenizer::kTypeBracket, 0, "【", ""}}, "wiki 【"},
        {{{tokenizer::kTypeProtected, 1, "섹\uE001", "섹\uE001"}, {tokenizer::kTypeBracket, 0, "【", ""}}, "섹\uE001 【"},
        {{{tokenizer::kTypeMarkup, 3, "</b>", "</b>"}, {tokenizer::kTypeBracket, 0, "【", ""}}, "</b>【"},
        {{{tokenizer::kTypeJapanese, 0, "왔다.", ""}, {tokenizer::kTypeAsciiSymbol, 0, "\\n", ""}, {tokenizer::kTypeBracket, 0, "【", ""}},
         "왔다.\\n【"},
        {{{tokenizer::kTypeJapanese, 0, "이름은", ""}, {tokenizer::kTypeAsciiSymbol, 0, "%s", ""}, {tokenizer::kTypeBracket, 0, "【", ""}},
         "이름은%s【"},
        {{{tokenizer::kTypeJapanese, 0, "그는", ""}, {tokenizer::kTypeNewline, 0, "\n", ""}, {tokenizer::kTypeBracket, 0, "【", ""}},
         "그는\n【"},
        {{{tokenizer::kTypeBracket, 0, "【", ""}}, "【"},
    };
    for (const bool cleanup : {false, true}) {
        Settings settings;
        settings.cleanup = cleanup;
        for (const Case& c : cases) {
            Pieces out;
            EmitSynchronousOutput(c.tokens, 0, static_cast<int>(c.tokens.size()) - 1, settings, out);
            HD_CHECK_EQ(String(out), c.expected);
        }
    }
}

// A word span that a rewrite read anew writes its new Korean whole, shorter or longer than the span's
// source text, and keeps what followed the source text (바삭바삭 → 척척, not 척척바삭).
HD_TEST(compose_emit_reread_span_length) {
    struct Case {
        std::vector<TokenText> tokens;
        const char* expected;
    };
    const Case cases[] = {
        {{{tokenizer::kTypeProtected, 1, "바삭바삭", "척척", 12}, {tokenizer::kTypeJapanese, 0, " 간다", ""}}, "척척 간다"},
        {{{tokenizer::kTypeProtected, 1, "바삭바삭 ", "척척", 12}, {tokenizer::kTypeJapanese, 0, "간다", ""}}, "척척 간다"},
        {{{tokenizer::kTypeProtected, 1, "찡", "찔끔", 3}, {tokenizer::kTypeJapanese, 0, " 또", ""}}, "찔끔 또"},
        {{{tokenizer::kTypeProtected, 1, "wiki", "wiki"}, {tokenizer::kTypeJapanese, 0, " 문서", ""}}, "wiki 문서"},
    };
    Settings settings;
    for (const Case& c : cases) {
        Pieces out;
        EmitSynchronousOutput(c.tokens, 0, static_cast<int>(c.tokens.size()) - 1, settings, out);
        HD_CHECK_EQ(String(out), c.expected);
    }
}

HD_TEST(compose_comma_before_symbol_run) {
    struct Case {
        const char* symbols;
        int type;
        const char* expected;
        bool text = true;
    };
    const Case cases[] = {
        {"％＆＄＃", tokenizer::kTypeSymbol, "마인, ％＆＄＃."},
        {"……", tokenizer::kTypeSymbol, "마인, ……."},
        {"❩", tokenizer::kTypeSymbol, "마인,❩."},
        {"”", tokenizer::kTypeSymbol, "마인,”."},
        {"【", tokenizer::kTypeBracket, "마인, 【."},
        {"％＆＄＃", tokenizer::kTypeSymbol, "마인,％＆＄＃.", false},
    };
    for (const Case& c : cases) {
        std::vector<TokenText> tokens = {
            {tokenizer::kTypeJapanese, 0, "マイン、", ""},
            {c.type, 0, c.symbols, ""},
            {tokenizer::kTypeSentenceEnd, 0, ".", ""},
            {tokenizer::kTypeTruncated, 0, "", ""},
        };
        std::vector<ResolvedItem> items(2);
        items[0].surface = "マイン";
        items[0].entry = items[0].first = {"130", "", "마인"};
        items[1].surface = "、";
        items[1].offset = 9;
        items[1].entry = items[1].first = {"600", "", ","};
        for (ResolvedItem& item : items) {
            item.length = static_cast<int>(item.surface.size());
            item.selected = 0;
        }
        Nodes nodes;
        BuildItems(items, tokens, nodes);
        Composer composer;
        Families families;
        Settings settings;
        settings.text = c.text;
        Pieces result;
        composer.Compose(items, tokens, 0, 2, {}, settings, families, result);
        HD_CHECK_EQ(String(result), c.expected);
    }
}

// A word that starts with a sign (+10, Ⅳ, α) is written straight on to a noun row and to an adjective
// whose ending row makes a noun (ending.nominal), and apart after any other row: a particle, a noun
// row that does not read as a bare noun (gram Nn), a pronoun, an adverb, an adnominal, another ending (あるため 있기
// 때문에, the final さ of いいさ 좋아, そうさ 그래).
HD_TEST(compose_sign_led_word_after_noun) {
    struct Placed {
        const char *surface, *code, *target;
        const char* endingSurface = "";
        const char* ending = "";
        const char* tags = "";
    };
    struct Case {
        std::vector<Placed> words;
        const char* sign;
        int type;
        const char* expected;
    };
    const Case cases[] = {
        {{{"盾", "110", "방패"}}, "+10", tokenizer::kTypeAsciiSymbol, "방패+10."},
        {{{"剣", "110", "검"}}, "+3", tokenizer::kTypeAsciiSymbol, "검+3."},
        {{{"攻撃力", "110", "공격력"}}, "-5", tokenizer::kTypeAsciiSymbol, "공격력-5."},
        {{{"ステージ", "110", "스테이지"}}, "Ⅳ", tokenizer::kTypeSymbol, "스테이지Ⅳ."},
        {{{"おまけ", "110", "덤"}}, "α", tokenizer::kTypeSymbol, "덤α."},
        {{{"あ", "900", "있기 때문에", "るため"}}, "α", tokenizer::kTypeSymbol, "있기 때문에 α."},
        {{{"レベル", "110", "레벨"}, {"が", "200", "이"}}, "+1", tokenizer::kTypeAsciiSymbol, "레벨이 +1."},
        {{{"これ", "120", "이것"}, {"は", "200", "은"}}, "①", tokenizer::kTypeSymbol, "이것은 ①."},
        {{{"答えは", "110", "대답은", "", "", "Nn"}}, "②", tokenizer::kTypeSymbol, "대답은 ②."},
        {{{"素早", "700", "재$C1@", "さ", "8"}}, "+2", tokenizer::kTypeAsciiSymbol, "재빠름+2."},
        {{{"い", "700", "$DE@", "さ", "6"}}, "+1", tokenizer::kTypeAsciiSymbol, "좋아 +1."},
        {{{"そう", "800", "그%C5@", "さ", "8"}}, "+1", tokenizer::kTypeAsciiSymbol, "그래 +1."},
        {{{"ここで", "300", "여기서"}}, "①", tokenizer::kTypeSymbol, "여기서 ①."},
        {{{"その", "000", "그"}}, "①", tokenizer::kTypeSymbol, "그 ①."},
        {{{"私たち", "120", "우리"}}, "①", tokenizer::kTypeSymbol, "우리 ①."},
        {{{"こと", "110", "것"}}, "②", tokenizer::kTypeSymbol, "것②."},
        {{{"開", "900", "열린", "いた"}}, "β", tokenizer::kTypeSymbol, "열린 β."},
        {{{"確率", "110", "확률"}, {"は", "200", "은"}}, "50%", tokenizer::kTypeAsciiSymbol, "확률은 50%."},
    };
    for (const Case& c : cases) {
        std::string source;
        for (const Placed& p : c.words) source += p.surface;
        std::vector<TokenText> tokens = {
            {tokenizer::kTypeJapanese, 0, source, ""},
            {c.type, 0, c.sign, ""},
            {tokenizer::kTypeSentenceEnd, 0, ".", ""},
            {tokenizer::kTypeTruncated, 0, "", ""},
        };
        std::vector<ResolvedItem> items;
        int offset = 0;
        for (const Placed& p : c.words) {
            ResolvedItem item;
            item.offset = offset;
            item.surface = p.surface;
            item.length = static_cast<int>(item.surface.size());
            offset += item.length;
            item.selected = 0;
            item.first = item.entry = {p.code, p.tags, p.target};
            if (*p.endingSurface != '\0') {
                item.directIndex = 0;
                item.ending = {"500", "", p.ending};
                item.endingSurface = p.endingSurface;
            }
            items.push_back(std::move(item));
        }
        ResolvedItem sign;
        sign.tokenIndex = 1;
        sign.surface = c.sign;
        sign.length = static_cast<int>(sign.surface.size());
        sign.selected = 0;
        sign.first = sign.entry = {"110", "", c.sign};
        items.push_back(std::move(sign));
        Nodes nodes;
        BuildItems(items, tokens, nodes);
        Composer composer;
        Families families;
        Settings settings;
        settings.text = true;
        settings.literal = true;
        Pieces result;
        composer.Compose(items, tokens, 0, 2, {}, settings, families, result);
        HD_CHECK_EQ(String(result), c.expected);
    }
}

// The negative auxiliary 않다 of a verb says the verb's present before 다고 (놓치지는 않는다고), but keeps
// its adjective form after a verb read as a state (할 수 있지는 않다고).
HD_TEST(compose_negative_auxiliary_after_state) {
    const CompositionCase cases[] = {
        {{{"逃が", "433", "", "놓&AO@", "1지는"}, {"しな", "7N0", "XnSkJsAv", "$DH@", "1다고"}}, {1, 2}, "놓치지는 않는다고."},
        {{{"でき", "4U7", "Ma", "할 수 &HN@", "1지는"}, {"しな", "7N0", "XnSkJsAv", "$DH@", "1다고"}}, {1, 2}, "할 수 있지는 않다고."},
    };
    for (const auto& c : cases) CheckComposition(c);
}
