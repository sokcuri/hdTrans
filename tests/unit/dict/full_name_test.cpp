// The rows of full names in the name layer: their two words, where the whole name stands, and the base
// words that hide them.
#include <optional>
#include <string>
#include <utility>

#include "core/dict/snapshot.h"
#include "hdtest.h"

using namespace hdTrans::dict;

namespace {

const Snapshot* Dictionary() {
    static const LoadResult loaded = Load({
        {0, "base.tsv",
         "key\tko\tpos\tsem\tgram\tdict\tid\n"
         "一氏\t이치우지\tN130\tQPN\tWa\tGN\t1\n"
         "一家\t일가\tN110\t\t\tGN\t29\n"
         "初期\t초기\tN110\t\t\tGN\t2\n"
         "装備\t장비\tN110\t\t\tGN\t3\n"
         "化野\t아다시노\tN130\tVPl\t\tGN\t4\n"
         "折口信夫\t절구신부\tN110\t\t\tSO\t5\n"
         "宮本武蔵\t미야모토 무사시\tN130\tVHn\t\tGN\t6\n"
         "森一郎\t신이치로\tN130\tQPN\tWb\tGN\t7\n"
         "社長\t사장\tN110\tVHnUAq\t\tGN\t8\n"
         "夫社\t부사\tN110\t\t\tGN\t9\n"
         "新首相\t신임 총리\tN110\t\t\tGN\t10\n"
         "平氏\t다이라 씨\tN110\tVHn\t\tGN\t21\n"
         "助教\t조교\tN110\tVHnUAq\t\tGN\t25\n"
         "助教授\t조교수\tN110\tVHnUAq\t\tGN\t26\n"
         "博士\t박사\tN110\tVHnUAq\t\tGN\t27\n"
         "子役\t아역\tN110\tVHnUQf\t\tGN\t35\n"
         "なに\t뭐\tN110\t\t\tGN\t36\n"
         "なが\t$J3@\tH7M0\t\t\tGN\t37\n"
         "さらに\t더욱\tE301\t\t\tGN\t38\n"
         "まだ\t아직\tP251\t\t\tGN\t39\n"
         "つか\t잡&AA@\tM440\t\t\tGN\t40\n"
         "み\t&AY@\tM437\t\t\tGN\t41\n"
         "なの\t(이)야\tP210\t\t\tGN\t42\n"
         "かな\t일까\tP200\t\t\tGN\t43\n"
         "ここ\t여기\tN120\t\t\tGN\t44\n"
         "大谷\t오오타니\tN130\tQPN\tWa\tGN\t63\n"
         "光瑞\t코즈이\tN130\tQPN\tWb\tGN\t64\n"
         "信夫\t노부오\tN130\tQPN\tWb\tGN\t65\n"
         "伊東\t이토우\tN130\tQPN\tWa\tGN\t68\n"
         "石\t이시\tN130\tQPN\tWa\tGN\t70\n"
         "石井\t이시이\tN130\tQPN\tWa\tGN\t71\n"
         "さやか\t사아야카\tN130\tQPN\tWb\tGN\t72\n"
         "強\t강$AB@\tH7M0\t\t\tGN\t73\n"
         "仁\t히토시\tN130\tQPN\tWb\tGN\t74\n"
         "仁氏\t진씨\tN110\t\t\tGN\t75\n"},
        {0, "names.tsv",
         "#! layer=names\n"
         "key\tko\tpos\tsem\tgram\tdict\tid\n"
         "折口信夫\t오리구치 시노부\tN130\tQPNVHn\t\tGN\t11\n"
         "斎藤一\t사이토 하지메\tN130\tQPNVHn\t\tGN\t12\n"
         "奥むめお\t오쿠 무메오\tN130\tQPNVHn\t\tGN\t13\n"
         "初期装備\t초기 장비\tN130\tQPNVHn\t\tGN\t14\n"
         "化野丸尾\t아다시노 마루오\tN130\tQPNVHn\t\tGN\t15\n"
         "武田晴信入道\t다케다 하루노부 뉴도\tN130\tQPNVHn\t\tGN\t16\n"
         "大和心\t야마토 정신\tN110\t\t\tGN\t17\n"
         "森一郎\t모리 이치로\tN130\tQPNVHn\t\tGN\t18\n"
         "斎藤\t사이토\tN130\tQPNVHn\tWa\tGN\t19\n"
         "斎藤新\t사이토 아라타\tN130\tQPNVHn\t\tGN\t20\n"
         "斎藤准\t사이토 준\tN130\tQPNVHn\t\tGN\t22\n"
         "斎藤大\t사이토 다이\tN130\tQPNVHn\t\tGN\t23\n"
         "大助\t다이스케\tN130\tQPNVHn\tWb\tGN\t24\n"
         "一博\t카즈히로\tN130\tQPNVHn\tWb\tGN\t28\n"
         "関\t세키\tN130\tQPNVHn\tWa\tGN\t30\n"
         "関和\t세키와\tN130\tQPNVHn\tWa\tGN\t31\n"
         "知\t사토루\tN130\tQPNVHn\tWb\tGN\t32\n"
         "和知\t와치\tN130\tQPNVHn\tWb\tGN\t33\n"
         "関和知\t세키 와치\tN130\tQPNVHn\t\tGN\t34\n"
         "久美子\t쿠미코\tN130\tQPNVHn\tWb\tGN\t45\n"
         "ひなの\t히나노\tN130\tQPNVHn\tWb\tGN\t46\n"
         "はるか\t하루카\tN130\tQPNVHn\tWb\tGN\t47\n"
         "はるな\t하루나\tN130\tQPNVHn\tWb\tGN\t62\n"
         "斎藤久美\t사이토 쿠미\tN130\tQPNVHn\t\tGN\t48\n"
         "斎藤ひな\t사이토 히나\tN130\tQPNVHn\t\tGN\t49\n"
         "斎藤はる\t사이토 하루\tN130\tQPNVHn\t\tGN\t50\n"
         "斎藤はな\t사이토 하나\tN130\tQPNVHn\t\tGN\t51\n"
         "斎藤さら\t사이토 사라\tN130\tQPNVHn\t\tGN\t52\n"
         "斎藤はま\t사이토 하마\tN130\tQPNVHn\t\tGN\t53\n"
         "斎藤はつ\t사이토 하츠\tN130\tQPNVHn\t\tGN\t54\n"
         "斎藤とみ\t사이토 토미\tN130\tQPNVHn\t\tGN\t55\n"
         "斎藤なの\t사이토 나노\tN130\tQPNVHn\t\tGN\t56\n"
         "斎藤かな\t사이토 카나\tN130\tQPNVHn\t\tGN\t57\n"
         "斎藤ここ\t사이토 코코\tN130\tQPNVHn\t\tGN\t58\n"
         "斎藤いく\t사이토 이쿠\tN130\tQPNVHn\t\tGN\t59\n"
         "斎藤あたり\t사이토 아타리\tN130\tQPNVHn\t\tGN\t60\n"
         "盲目のもの\t눈먼 자\tN130\tQPNVHn\t\tGN\t61\n"
         "大谷\t오타니\tN130\tQPNVHn\tWa\tGN\t66\n"
         "大谷光瑞\t오타니 고즈이\tN130\tQPNVHn\t\tGN\t67\n"
         "伊東一\t이토 하지메\tN130\tQPNVHn\t\tGN\t69\n"
         "伊東信子\t이토 노부코\tN130\tQPNVHn\t\tGN\t80\n"
         "一\t이치\tN130\tQPNVHn\tWb\tGN\t79\n"
         "斎藤強\t사이토 츠요시\tN130\tQPNVHn\t\tGN\t76\n"
         "斎藤仁\t사이토 진\tN130\tQPNVHn\t\tGN\t77\n"
         "斎藤仁\t사이토 히토시\tN130\tQPNVHn\t\tGN\t78\n"},
    });
    return loaded.snapshot.get();
}

// The close of the key at the start of text, -1 for none.
int Close(const Snapshot& snap, const std::string& key, const std::string& after, const std::string& before = "") {
    const std::optional<std::size_t> close = snap.FullNameClose(key + after, key.size(), before);
    return close ? static_cast<int>(*close) : -1;
}

}  // namespace

HD_TEST(full_name_words) {
    const Snapshot* snap = Dictionary();
    HD_REQUIRE(snap != nullptr);
    const auto words = [&](const char* key) {
        const auto [surname, given] = snap->FullName(key);
        return std::string(surname) + "/" + std::string(given);
    };
    HD_CHECK_EQ(words("折口信夫"), std::string("오리구치/시노부"));
    HD_CHECK_EQ(words("奥むめお"), std::string("오쿠/무메오"));
    // A place that the base dictionary writes by its Japanese reading begins a name; two nouns in their Korean do not.
    HD_CHECK_EQ(words("化野丸尾"), std::string("아다시노/마루오"));
    HD_CHECK_EQ(words("初期装備"), std::string("/"));
    // Three words, no person, no row.
    HD_CHECK_EQ(words("武田晴信入道"), std::string("/"));
    HD_CHECK_EQ(words("大和心"), std::string("/"));
    HD_CHECK_EQ(words("柳田國男"), std::string("/"));
}

HD_TEST(full_name_row_of_the_dictionaries) {
    const Snapshot* snap = Dictionary();
    HD_REQUIRE(snap != nullptr);
    HD_CHECK_EQ(snap->FullNameRow("宮本武蔵"), std::string("미야모토 무사시"));
    HD_CHECK_EQ(snap->FullNameRow("折口信夫"), std::string("오리구치 시노부"));
    HD_CHECK_EQ(snap->FullNameRow("森一郎"), std::string());  // a given name in the base dictionary
    HD_CHECK_EQ(snap->FullNameRow("柳田國男"), std::string());
    HD_CHECK(snap->UsedWord("宮本武蔵"));
    HD_CHECK(!snap->UsedWord("折口信夫"));  // a row that no lookup gives
    HD_CHECK(!snap->UsedWord("柳田國男"));
}

HD_TEST(full_name_cut_of_the_row) {
    const Snapshot* snap = Dictionary();
    HD_REQUIRE(snap != nullptr);
    const auto elsewhere = [&](const std::string& surname, const std::string& given) { return snap->CutElsewhere(surname + given, surname.size()); };
    HD_CHECK(elsewhere("関和", "知"));
    HD_CHECK(!elsewhere("関", "和知"));
    HD_CHECK(!elsewhere("折口", "信夫"));  // no rows of the parts read the words of the row at any cut
    HD_CHECK(!elsewhere("斎藤", "大助"));  // no row
}

// Of two rows of a name the one that its parts read.
HD_TEST(full_name_of_two_rows) {
    const Snapshot* snap = Dictionary();
    HD_REQUIRE(snap != nullptr);
    HD_CHECK_EQ(std::string(snap->FullNameOfParts("斎藤仁").second), std::string("히토시"));
    HD_CHECK_EQ(std::string(snap->FullNameOfParts("斎藤新").second), std::string("아라타"));
    HD_CHECK_EQ(std::string(snap->FullNameOfParts("斎藤仁", "사이토", "히토시").second), std::string("히토시"));
    HD_CHECK_EQ(std::string(snap->FullNameOfParts("斎藤仁", "사이토", "마사시").second), std::string("진"));
    LookupContext alone;
    const auto named = [&](const char* text) {
        for (const Candidate& c : snap->GetWordInfo(text, LookupMode::General, alone).list) {
            if (c.source == "斎藤仁") return std::string(c.target);
        }
        return std::string();
    };
    HD_CHECK_EQ(named("斎藤仁"), std::string("사이토 진"));
    HD_CHECK_EQ(named("斎藤仁氏が来た"), std::string("사이토 히토시"));
}

// Each word as the row of that part alone writes the same kana; another reading stays as in the row.
HD_TEST(full_name_spelled_by_parts) {
    const Snapshot* snap = Dictionary();
    HD_REQUIRE(snap != nullptr);
    HD_CHECK_EQ(snap->SpelledByParts("大谷光瑞", "오타니 고즈이"), std::string("오오타니 코즈이"));
    HD_CHECK_EQ(snap->SpelledByParts("大谷光瑞", "오타니 미츠요"), std::string("오오타니 미츠요"));
    HD_CHECK_EQ(snap->SpelledByParts("折口信夫", "오리구치 시노부"), std::string("오리구치 시노부"));
    HD_CHECK_EQ(snap->SpelledByParts("大谷光瑞", "오타니"), std::string("오타니"));
    // A part in kana is spelled as in the row, and the surname is the one before it (石井, not 石 이시).
    HD_CHECK_EQ(snap->SpelledByParts("石井さやか", "이시이 사야카"), std::string("이시이 사야카"));
    HD_CHECK_EQ(snap->SpelledByParts("石井仁", "이시이 진"), std::string("이시이 진"));
}

HD_TEST(name_title_length) {
    const Snapshot* snap = Dictionary();
    HD_REQUIRE(snap != nullptr);
    const auto title = [&](const std::string& text) { return static_cast<int>(snap->NameTitle(text)); };
    HD_CHECK_EQ(title("さんが"), 6);
    HD_CHECK_EQ(title("氏は"), 3);
    HD_CHECK_EQ(title("警部補は"), 9);
    HD_CHECK_EQ(title("社長が"), 6);  // a noun of a job of the base dictionary
    HD_CHECK_EQ(title("助教授が"), 9);  // longer than the title 助教
    HD_CHECK_EQ(title("装備が"), 0);
    HD_CHECK_EQ(title("平氏が"), 0);  // persons, but no job or rank
    HD_CHECK_EQ(title(""), 0);
}

HD_TEST(full_name_close) {
    const Snapshot* snap = Dictionary();
    HD_REQUIRE(snap != nullptr);
    HD_CHECK_EQ(Close(*snap, "斎藤一", "氏が来た"), 3);
    HD_CHECK_EQ(Close(*snap, "折口信夫", "さんが"), 6);
    HD_CHECK_EQ(Close(*snap, "折口信夫", "社長が"), 6);
    HD_CHECK_EQ(Close(*snap, "奥むめお", "は話した"), 3);
    HD_CHECK_EQ(Close(*snap, "折口信夫", ""), 0);
    HD_CHECK_EQ(Close(*snap, "折口信夫", "「はい」"), 0);
    HD_CHECK_EQ(Close(*snap, "折口信夫", "妻"), 0);  // no follower of a name
    HD_CHECK_EQ(Close(*snap, "折口信夫", "なら"), 6);
    HD_CHECK_EQ(Close(*snap, "折口信夫", "役の"), 3);
    HD_CHECK_EQ(Close(*snap, "奥むめお", "から"), 6);
    HD_CHECK_EQ(Close(*snap, "奥むめお", "だ。"), 3);
    HD_CHECK_EQ(Close(*snap, "奥むめお", "らが"), 3);
    // The name goes on, kanji stands before it, or the key is no full name.
    HD_CHECK_EQ(Close(*snap, "奥むめお", "のさん"), -1);
    HD_CHECK_EQ(Close(*snap, "折口信夫", "さん", "故"), -1);
    HD_CHECK_EQ(Close(*snap, "初期装備", "は"), -1);
    // The last kanji may begin the title, or the first one of the title may end the given name before another title.
    HD_CHECK_EQ(Close(*snap, "斎藤新", "首相が"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤准", "教授が"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤大", "助教授が"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤大", "助教が"), 6);
    HD_CHECK_EQ(Close(*snap, "斎藤一", "博士が"), 6);
    HD_CHECK_EQ(Close(*snap, "斎藤新", "さんが"), 6);
    HD_CHECK_EQ(Close(*snap, "斎藤大", "教授が"), 6);
}

// A longer given name of the dictionaries after the same surname is the one meant.
HD_TEST(full_name_close_longer_given_name) {
    const Snapshot* snap = Dictionary();
    HD_REQUIRE(snap != nullptr);
    HD_CHECK_EQ(Close(*snap, "斎藤ひな", "が来た"), 3);
    HD_CHECK_EQ(Close(*snap, "斎藤ひな", "の話"), 3);
    HD_CHECK_EQ(Close(*snap, "斎藤ひな", "のが来た"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤ひな", "の。"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤はる", "から"), 6);
    HD_CHECK_EQ(Close(*snap, "斎藤はる", "か使う"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤はる", "なのか"), -1);  // はるな and の
    HD_CHECK_EQ(Close(*snap, "斎藤はる", "なら"), 6);
    HD_CHECK_EQ(Close(*snap, "斎藤久美", "子役の"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤久美", "役の"), 3);
    HD_CHECK_EQ(Close(*snap, "斎藤久美", "子"), -1);
}

// Words of the kana after the surname alone are no given name.
HD_TEST(full_name_close_kana_words) {
    const Snapshot* snap = Dictionary();
    HD_REQUIRE(snap != nullptr);
    HD_CHECK_EQ(Close(*snap, "斎藤はな", "が来た"), 3);
    HD_CHECK_EQ(Close(*snap, "斎藤はな", "がい"), -1);  // は and ながい
    HD_CHECK_EQ(Close(*snap, "斎藤はな", "にが"), -1);  // は and なに
    HD_CHECK_EQ(Close(*snap, "斎藤さら", "が"), 3);
    HD_CHECK_EQ(Close(*snap, "斎藤さら", "に点を"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤はま", "さんが"), 6);
    HD_CHECK_EQ(Close(*snap, "斎藤はま", "だ来ない"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤はつ", "かんだ"), -1);  // は and つかん
    HD_CHECK_EQ(Close(*snap, "斎藤はつ", "か。"), 3);
    HD_CHECK_EQ(Close(*snap, "斎藤とみ", "られる"), -1);  // と and みられる
    HD_CHECK_EQ(Close(*snap, "斎藤とみ", "らが"), 3);
    // A particle, a pronoun, a follower of a name, a verb.
    HD_CHECK_EQ(Close(*snap, "斎藤なの", "だ"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤なの", "さんだ"), 6);
    HD_CHECK_EQ(Close(*snap, "斎藤かな", "だ"), 3);
    HD_CHECK_EQ(Close(*snap, "斎藤かな", "って"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤ここ", "から"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤あたり", "まで"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤いく", "よ"), -1);
    HD_CHECK_EQ(Close(*snap, "斎藤いく", "が"), 3);
    // A phrase with a row of two words.
    HD_CHECK_EQ(Close(*snap, "盲目のもの", "だ"), -1);
}

// The word that the end of the name makes with the honorific or the title hides no row of the full name.
HD_TEST(full_name_before_honorific_lookup) {
    const Snapshot* snap = Dictionary();
    HD_REQUIRE(snap != nullptr);
    LookupContext alone;
    const auto reads = [&](const char* text, const char* ko) {
        for (const Candidate& c : snap->GetWordInfo(text, LookupMode::General, alone).list) {
            if (c.target == ko) return true;
        }
        return false;
    };
    HD_CHECK(reads("斎藤一氏が来た", "사이토 하지메"));
    HD_CHECK(reads("折口信夫は来た", "오리구치 시노부"));
    HD_CHECK(reads("折口信夫社長が来た", "오리구치 시노부"));
    HD_CHECK(reads("斎藤一氏宅", "사이토 하지메"));
    HD_CHECK(reads("折口信夫なら来た", "오리구치 시노부"));
    HD_CHECK(reads("折口信夫記念館", "오리구치 시노부"));
    // The row in the place of the parts is spelled as they are, but beside a part without a row as the row.
    HD_CHECK(reads("伊東一氏が来た", "이토우 하지메"));
    HD_CHECK(!reads("伊東一氏が来た", "이토 하지메"));
    HD_CHECK(reads("伊東信子氏が来た", "이토 노부코"));
    HD_CHECK(!reads("伊東信子氏が来た", "이토우 노부코"));
    HD_CHECK(reads("斎藤強が来た", "사이토 츠요시"));
    HD_CHECK(!reads("斎藤強かった", "사이토 츠요시"));
    HD_CHECK(!reads("斎藤一家", "사이토 하지메"));
    HD_CHECK(!reads("斎藤新首相が来た", "사이토 아라타"));
}
