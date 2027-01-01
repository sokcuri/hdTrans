// The honorific after a name: ちゃん and と after a name that the dictionary also reads as a
// proper noun (ふたばちゃんと), the katakana honorific after a name in hiragana (ふたばチャン)
// and after a katakana name whose dictionary row only spells its sound (フタバチャン).
#include <string>
#include <vector>

#include "core/dict/snapshot.h"
#include "core/engine/driver.h"
#include "hdtest.h"

// A full name whose given name is kana reads by its row before an honorific, a title and a particle,
// and by its parts where the kana goes on.
HD_TEST(word_full_name_with_kana_given_name) {
    const std::string header = "key\tko\tpos\tsem\tgram\tdict\trule\tid\tctx\n";
    const auto loaded = hdTrans::dict::Load({
        {0, "base.tsv",
         header +
             "奥\t안쪽\tN110\t\t\tGN\t0\t1\t\n"
             "さん\t씨\tN110\t\tTu\tGN\t0\t2\t\n"
             "先生\t선생님\tN110\tVHn\tTu\tGN\t0\t3\t\n"
             "は\t(은)는\tP200\t\t\tGN\t0\t4\t\n"
             "の\t의\tP200\t\t\tGN\t0\t5\t\n"
             "本\t책\tN110\t\t\tGN\t0\t6\t\n"},
        {0, "names.tsv", "#! layer=names\n" + header + "奥むめお\t오쿠 무메오\tN130\tQPNVHn\t\tGN\t0\t9\t\n"},
    });
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    const auto generated = hdTrans::internal::NewGenerated(*loaded.snapshot);
    const struct {
        const char* input;
        const char* want;
    } cases[] = {
        {"奥むめお", "오쿠 무메오"},
        {"奥むめおさん", "오쿠 무메오 씨"},
        {"奥むめお先生", "오쿠 무메오 선생님"},
        {"奥むめおは", "오쿠 무메오는"},
        {"奥むめおの本", "오쿠 무메오의 책"},
    };
    for (const auto& c : cases) {
        const std::string input = c.input;
        const auto out = hdTrans::internal::TranslateDocument(*loaded.snapshot, *generated, {&input, 1}, {}, {});
        HD_REQUIRE(out.size() == 1);
        HD_CHECK_EQ(out[0], std::string(c.want));
    }
}

HD_TEST(word_name_honorific_after_proper_noun) {
    const std::string header = "key\tko\tpos\tsem\tgram\tdict\trule\tid\tctx\n";
    const std::vector<hdTrans::dict::File> files = {
        {0, "base.tsv",
         header +
             "ふたば\t후타바\tI130\t\t\tGN\t0\t1\t\n"
             "フタバ\t후타바\tN110\t\t\tGN\t0\t2\t\n"
             "ちゃんと\t제대로\tE300\t\t\tGN\t0\t3\t\n"
             "ちゃん\t짱\tN110\tVHn\tTu\tGN\t0\t4\t\n"
             "と\t(와)과\tP200\t\t\tGN\t0\t5\t\n"
             "が\t(이)가\tP200\t\t\tGN\t0\t6\t\n"
             "ここ\t여기\tI120\t\t\tGN\t0\t8\t\n"
             "アリス\t앨리스\tN110\tVHn\t\tGN\t0\t11\t\n"
             "マスク\t마스크\tN110\t\t\tGN\t0\t12\t\n"},
        {0, "names.tsv",
         "#! layer=names\n" + header + "ふたば\t후타바\tN130\tQPNVHn\tWb\tGN\t0\t9\t\n" +
             "アリス\t앨리스\tN130\tQPNVHn\tWb\tGN\t0\t13\t\n"},
    };
    const auto loaded = hdTrans::dict::Load(files);
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    const auto generated = hdTrans::internal::NewGenerated(*loaded.snapshot);
    struct Case {
        const char* input;
        const char* want;
    };
    const Case cases[] = {
        {"ふたばちゃんと", "후타바짱과"},
        {"ふたばチャンが", "후타바짱이"},
        {"フタバチャンが", "후타바짱이"},
        // A katakana name of the name layer, and a common word.
        {"アリスちゃんと", "앨리스짱과"},
        {"マスクちゃんと", "마스크 제대로"},
        // No person of the name layer before the adverb.
        {"ここちゃんと", "여기 제대로"},
    };
    for (const Case& c : cases) {
        const std::string input = c.input;
        const auto out = hdTrans::internal::TranslateDocument(*loaded.snapshot, *generated, {&input, 1}, {}, {});
        HD_REQUIRE(out.size() == 1);
        HD_CHECK_EQ(out[0], std::string(c.want));
    }
}
