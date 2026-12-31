#pragma once
// Label, honorific and role vocabulary shared by the registry and the document context.
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace hdTrans::names::internal {

// Whether p may be the label of a plain-text form.
bool PlainLabel(std::string_view p);
// Whether a label is a role (a group or a non-name) rather than a name.
bool LabelRole(std::string_view p);
// Whether t is a role word, or contains の and is not hiragana alone.
bool RoleLike(std::string_view t);
// X of a label Xの父 (and its relatives), when p is one.
bool ParentLabel(std::string_view p, std::string& x);

// The most characters a bracketed group of a caption lead holds.
constexpr int kMaxCaptionGroup = 24;

// Whether s, from its line start, holds only caption marks: symbols and punctuation other than
// brackets and quotes (⚟, ≫, 》, ・, -, 📱), white space, and bracketed groups that close (an
// aside or a tag before a label: (会場内 笑い)(せいや), [無線](武)).
bool CaptionLead(std::string_view s);

// Whether a turn of speech starts at the end of s: a line start (CaptionLead), or the end of a sentence (。 or a mark of
// one, ♪, ≫, or … and a space) with only caption marks after it, where captions join their lines (失格です。 (春日)えっ？).
// With spaced, for round brackets, a space after a word in hiragana or a closed quote is enough too (失格です (春日)えっ？).
bool TurnLead(std::string_view s, bool spaced);

// Whether after opens with the ≫ that closes a ≪ of before: the words between are a quote, not a label.
bool AngleQuoteAt(std::string_view before, std::string_view after);

// The end of the group in round brackets that a caption line opens with after caption marks
// (（島田）では, ⚟（明）さい～！, (会場内 笑い)(せいや)世界), when an utterance follows it
// (SpeechAfterLabel): a speaker label or an aside, not a number ((1)では); 0 for none.
std::size_t CaptionLabelEnd(std::string_view line);

// Where a label that ≫ or 》 closes at the start of a caption ends: begin is the offset of the label, mark that of the closing
// mark and end the offset after it and the spaces after it, where speech follows (高橋≫でも, 》高橋》じゃ、); both 0 for none.
struct MarkedLabel {
    std::size_t begin = 0;
    std::size_t mark = 0;
    std::size_t end = 0;
};
MarkedLabel MarkedLabelOf(std::string_view line);
// Whether rest, the text after a label mark, starts speech: SpeechAfterLabel, or a conjunction of one
// kana before a comma (で、).
bool SpeechAfterMark(std::string_view rest);

// Whether the word between before and after is a part of a closed round-bracket speaker
// label at the start of a caption, followed by speech.
bool BracketLabelAt(std::string_view before, std::string_view after);
// Whether the word is the speaker of a voice in such a label ((アヤメの声)待って, (アヤメの心の声); spec LAY-46).
bool VoiceLabelAt(std::string_view before, std::string_view after);
// The same in square brackets ([のぼる]はい, ［たまお］うん; spec LEX-5800).
bool SquareLabelAt(std::string_view before, std::string_view after);
// The same in lenticular brackets, a name box before speech (【千里】「おはよう」; spec LEX-5941).
bool NameBoxAt(std::string_view before, std::string_view after);
// Whether after a word goes on as one gives the name of a person or a thing (_と申します, _っていいます).
bool GivenAsName(std::string_view after);

// Whether rest, the text after a speaker label in brackets, starts an utterance: there is text
// before the line ends, and it neither quotes the brackets with と or って nor starts with a
// particle of one kana that attaches to them ((人形)は、, (W)は西; not はい, では).
bool SpeechAfterLabel(std::string_view rest);

// The names of a label or a chain, honorifics removed.
std::vector<std::string> LabelParts(std::string_view k);

}  // namespace hdTrans::names::internal
