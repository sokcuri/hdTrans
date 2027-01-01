#include <cstdlib>
#include <string>

#include "core/engine/driver.h"
#include "hdtest.h"

using namespace hdTrans;

// Worker::WordAfterPast: a た before a word that starts with い, き, く or かっ is the past of its verb
// where that word reaches further than a form of たい and the word behind it, and stays たい where it
// does not (spec LEX-8760). One line for each way a verb and a word can stand there. The rows are the
// shipped ones, so the test needs HDTRANS_DICTS.
HD_TEST(word_after_past) {
    const char* dicts = std::getenv("HDTRANS_DICTS");
    if (dicts == nullptr || *dicts == '\0') return hdtest::Skip("HDTRANS_DICTS is not set");
    const auto loaded = dict::LoadFoldersTsv({dicts});
    HD_REQUIRE(loaded.snapshot != nullptr);
    const auto generated = internal::NewGenerated(*loaded.snapshot);
    struct Case {
        const char* input;
        const char* want;
    };
    const Case cases[] = {
        // Ichidan, する, 来る, godan す and (ら)れ verbs, a verb of one kana after て or a particle.
        {"食べたきのこ", "먹은 버섯"},
        {"用意したいくつかの料理", "준비한 몇개의 요리"},
        {"連れて来たいくつかの友達", "데려온 몇개의 친구"},
        {"話したいくつかの約束", "이야기한 몇개의 약속"},
        {"学校で把握されたいじめは多い", "학교에서 파악된 괴롭힘은 많다"},
        {"考えさせられたいくつかの話", "생각하게 된 몇개의 이야기"},
        {"見ていたいくつかの話", "보고 있던 몇개의 이야기"},
        {"日本にきたきっかけは", "일본에 온 계기는"},
        // A row with the verb's た in it: した, いた.
        {"女子生徒が死亡したいきさつ", "여학생이 사망한 경위"},
        {"泣いていたいきさつを聞く", "울던 경위를 듣는다"},
        // く and かっ, a word of two kana before a particle or a kanji, and an ending (きり) that starts the word.
        {"仲間と共にしたくだらない冒険", "동료와 함께 한 시시한 모험"},
        {"見つけたかっこいい店", "찾아낸 근사한 가게"},
        {"裏返しにされたいすに", "반대로 된 의자에"},
        {"用意されたいすにかける", "준비된 의자에 앉는다"},
        {"安定したいい試合でしたね", "안정된 좋은 경기였지요"},
        {"昨日見たきりんの写真", "어제 본 기린의 사진"},
        // The word ends with or before the word behind たい.
        {"行ってみたいとこ", "가 보고 싶은 곳"},
        {"一緒にいたいきもち", "함께 있고 싶은 기분"},
        {"食べたいくらいだ", "먹고 싶을 정도다"},
        {"勉強したくもない", "공부하고 싶은 것도 아니다"},
        {"食べたいりょうりがある", "먹고 싶은 요리가 있다"},
        // たかった, たい cut short, two kana that are a particle of a dialect, and another word at the た or the stem.
        {"食べたかったな", "먹고 싶었네"},
        {"食べたいきがする", "먹고 싶은 생각이 든다"},
        {"見たいっしょ", "보고 싶지"},
        {"見たいけえ", "보고 싶으니까"},
        {"着たきりの服", "단벌의 옷"},
        {"それたきびだね", "그것 모닥불이구나"},
        {"ついにきたきたきた", "마침내 왔다 왔다 왔다"},
        {"足がいたいきのうから", "다리가 아픈 어제부터"},
    };
    for (const Case& c : cases) {
        const std::string line = c.input;
        const auto out = internal::TranslateDocument(*loaded.snapshot, *generated, {&line, 1}, {}, {});
        HD_REQUIRE(out.size() == 1);
        HD_CHECK_EQ(out[0], std::string(c.want));
    }
    // The wish stays before a kana spelling that the search holds back behind たい (皆, 素肌), before と that quotes it, and
    // before a word that a long mark goes on.
    for (const std::string line : {"参加したいみなは集まれ", "勉強したいすはだがある", "勉強したいとゆうことは", "勉強したいけーき"}) {
        const auto out = internal::TranslateDocument(*loaded.snapshot, *generated, {&line, 1}, {}, {});
        HD_REQUIRE(out.size() == 1);
        HD_CHECK(out[0].find("싶") != std::string::npos);
    }
}
