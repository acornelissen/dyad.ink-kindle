// dip-q1f.9: the last sentence read before the reader's place, for the cover.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "dyadink/LastLine.h"
#include "dyadink/TypographySample.h"

using last_line::Word;

TEST(LastLine, LastCompleteSentenceOfThePage) {
  EXPECT_EQ(last_line::lastSentence("She waited. Then the door closed behind her. And so", 240),
            "Then the door closed behind her.");
}

TEST(LastLine, ClosingQuotesStayWithTheSentence) {
  EXPECT_EQ(last_line::lastSentence("He said, \xE2\x80\x9CRun.\xE2\x80\x9D She ran!", 240), "She ran!");
  EXPECT_EQ(last_line::lastSentence("First. \xE2\x80\x9CWhere now?\xE2\x80\x9D", 240),
            "\xE2\x80\x9CWhere now?\xE2\x80\x9D");
}

TEST(LastLine, EllipsisEndsASentence) {
  EXPECT_EQ(last_line::lastSentence("One. And then\xE2\x80\xA6 nothing", 240), "And then\xE2\x80\xA6");
}

TEST(LastLine, SentenceBegunOnAnEarlierPageIsMarkedAsCut) {
  EXPECT_EQ(last_line::lastSentence("the rest of it came home.", 240), "\xE2\x80\xA6the rest of it came home.");
}

TEST(LastLine, NoSentenceEndKeepsTheTail) {
  EXPECT_EQ(last_line::lastSentence("words running on and on", 12), "\xE2\x80\xA6on and on\xE2\x80\xA6");
}

TEST(LastLine, LongSentenceKeepsItsEnd) {
  const std::string text = "Start. " + std::string(300, 'a') + " the very end.";
  const std::string line = last_line::lastSentence(text, 40);
  EXPECT_LE(line.size(), 40u + 3u);
  EXPECT_EQ(line.substr(0, 3), "\xE2\x80\xA6");
  EXPECT_EQ(line.substr(line.size() - 13), "the very end.");
}

TEST(LastLine, EmptyTextGivesNothing) {
  EXPECT_EQ(last_line::lastSentence("", 240), "");
  EXPECT_EQ(last_line::lastSentence("   \n ", 240), "");
}

TEST(LastLine, CutsOnCharacterBoundaries) {
  // No spaces to cut at, and the cap lands inside a two-byte character.
  std::string text = "x";
  for (int i = 0; i < 10; ++i) text += "\xC3\xA9";
  const std::string line = last_line::lastSentence(text, 5);
  ASSERT_GT(line.size(), 3u);
  EXPECT_EQ(line.substr(0, 3), "\xE2\x80\xA6");
  EXPECT_EQ(static_cast<unsigned char>(line[3]), 0xC3) << "the text after the ellipsis starts on a character";
  // Between the two ellipses (cut at the front, running on at the end), whole two-byte characters.
  ASSERT_GE(line.size(), 6u);
  EXPECT_EQ(line.substr(line.size() - 3), "\xE2\x80\xA6");
  EXPECT_EQ((line.size() - 6) % 2, 0u);
}

TEST(LastLine, PageThatStartsAParagraphNeedsNoLeadingEllipsis) {
  EXPECT_EQ(last_line::lastSentence("She left at dawn.", 240, true), "She left at dawn.");
  EXPECT_EQ(last_line::lastSentence("She left at dawn.", 240, false), "\xE2\x80\xA6She left at dawn.");
}

TEST(LastLine, JoinsWordsAndHyphenatedSplits) {
  // Layout hyphenation stores the prefix with the hyphen it added and flags it.
  const std::vector<Word> words = {{"The", false, false, false},
                                   {"exam-", true, true, false},
                                   {"ple", false, false, false},
                                   {"works.", false, true, false}};
  EXPECT_EQ(last_line::joinWords(words), "The example works.");
  // A line broken at the book's own hyphen keeps it, with no space.
  const std::vector<Word> dash = {{"well-", false, true, false}, {"known", false, false, false}};
  EXPECT_EQ(last_line::joinWords(dash), "well-known");
  // Mid-line, a spaced hyphen keeps its spaces.
  const std::vector<Word> spaced = {
      {"this", false, false, false}, {"-", false, false, false}, {"that", false, false, false}};
  EXPECT_EQ(last_line::joinWords(spaced), "this - that");
}

TEST(LastLine, CompoundsAndDashPairsStayJoinedMidLine) {
  // The layout keeps unspaced compounds and dash pairs as separate tokens.
  const std::vector<Word> compound = {{"a", false, false, false},
                                      {"well-", false, false, false},
                                      {"known", false, false, false},
                                      {"tale", false, false, false}};
  EXPECT_EQ(last_line::joinWords(compound), "a well-known tale");
  const std::vector<Word> emDash = {{"foo\xE2\x80\x94", false, false, false}, {"bar", false, false, false}};
  EXPECT_EQ(last_line::joinWords(emDash),
            "foo\xE2\x80\x94"
            "bar");
  const std::vector<Word> enDash = {{"1990\xE2\x80\x93", false, false, false}, {"95", false, false, false}};
  EXPECT_EQ(last_line::joinWords(enDash),
            "1990\xE2\x80\x93"
            "95");
  // A dash on its own is spaced, like the hyphen.
  const std::vector<Word> spaced = {
      {"this", false, false, false}, {"\xE2\x80\x94", false, false, false}, {"that", false, false, false}};
  EXPECT_EQ(last_line::joinWords(spaced), "this \xE2\x80\x94 that");
}

TEST(LastLine, SourcePositionsDecideTheSpaces) {
  // 'She said <i>no</i>.' : the layout splits it into tokens that touch.
  Word she{"She", false, false, false, 0, 3};
  Word said{"said", false, false, false, 4, 8};
  Word no{"no", false, false, false, 9, 11};
  Word stop{".", false, true, false, 11, 12};
  EXPECT_EQ(last_line::joinWords({she, said, no, stop}), "She said no.");
  // A spaced dash in the source stays spaced, a dash pair stays joined.
  Word i{"I\xE2\x80\x94", false, false, false, 0, 4};
  Word me{"I", false, false, false, 5, 6};
  EXPECT_EQ(last_line::joinWords({i, me}), "I\xE2\x80\x94 I");
  Word foo{"foo\xE2\x80\x94", false, false, false, 0, 6};
  Word bar{"bar", false, false, false, 6, 9};
  EXPECT_EQ(last_line::joinWords({foo, bar}),
            "foo\xE2\x80\x94"
            "bar");
}

TEST(LastLine, ASpacedEllipsisIsOneSentenceEnd) {
  EXPECT_EQ(last_line::lastSentence("Start. I wonder . . .", 240), "I wonder . . .");
  EXPECT_EQ(last_line::lastSentence("Start. And then . . . . Silence. It went on . . . .", 240), "It went on . . . .");
}

TEST(LastLine, NeverLongerThanTheSavedCap) {
  // Begun on an earlier page, cut for length and with no end: an ellipsis at each end.
  const std::string text = std::string(600, 'a') + " " + std::string(600, 'b');
  EXPECT_LE(last_line::lastSentence(text, last_line::MAX_CHARS).size(), last_line::MAX_BYTES);
  const std::string sentence = "Start. " + std::string(600, 'c') + " end.";
  EXPECT_LE(last_line::lastSentence(sentence, last_line::MAX_CHARS).size(), last_line::MAX_BYTES);
}

TEST(LastLine, ParagraphsBreakSentences) {
  const std::vector<Word> words = {{"It", false, false, true},      {"ended.", false, true, false},
                                   {"Chapter", false, false, true}, {"Two", false, true, false},
                                   {"Rain", false, false, true},    {"fell.", false, true, false}};
  const std::string text = last_line::joinWords(words);
  EXPECT_EQ(text, "It ended.\nChapter Two\nRain fell.");
  EXPECT_EQ(last_line::lastSentence(text, 240), "Rain fell.");
  // A heading with no full stop does not run into the sentence after it.
  // Text with no sentence end runs on onto the next page.
  EXPECT_EQ(last_line::lastSentence("Chapter Two\nRain fell", 240), "Rain fell\xE2\x80\xA6");
  EXPECT_EQ(last_line::lastSentence("Rain fell", 240, true), "Rain fell\xE2\x80\xA6");
}

namespace {
// A stand-in for the cover's wrapping: ten bytes a line, whole words.
size_t fakeLines(const std::string& text) {
  size_t lines = 1, width = 0;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find(' ', pos);
    if (end == std::string::npos) end = text.size();
    const size_t word = end - pos;
    if (width > 0 && width + 1 + word > 10) {
      ++lines;
      width = word;
    } else {
      width += (width > 0 ? 1 : 0) + word;
    }
    pos = end + 1;
  }
  return lines;
}
}  // namespace

TEST(LastLine, FitKeepsTheEndBehindOneEllipsis) {
  const std::string line = "one two three four five six seven eight";
  const std::string fitted = last_line::fitTail(line, 2, fakeLines);
  EXPECT_LE(fakeLines(fitted), 2u);
  EXPECT_EQ(fitted.substr(0, 3), "\xE2\x80\xA6");
  EXPECT_EQ(fitted.find("\xE2\x80\xA6", 3), std::string::npos) << "one ellipsis only";
  EXPECT_EQ(fitted.substr(fitted.size() - 11), "seven eight");
  // Every word after the cut is kept: the fitted text is the line's own tail.
  EXPECT_NE(line.find(fitted.substr(3)), std::string::npos);
  EXPECT_EQ(last_line::fitTail("short one", 2, fakeLines), "short one");
}

TEST(LastLine, FitReplacesAnEllipsisAlreadyAtTheFront) {
  const std::string fitted = last_line::fitTail("\xE2\x80\xA6one two three four five six", 2, fakeLines);
  EXPECT_EQ(fitted.find("\xE2\x80\xA6", 3), std::string::npos);
  EXPECT_EQ(fitted.substr(0, 3), "\xE2\x80\xA6");
}

TEST(LastLine, WordsAreJoinedInSourceOrder) {
  // A right-to-left line is laid out in visual order, last word first.
  Word third{"three.", false, true, false, 8, 14};
  Word second{"two", false, false, false, 4, 7};
  Word first{"one", false, false, false, 0, 3};
  EXPECT_EQ(last_line::joinWords({third, second, first}), "one two three.");
}

TEST(LastLine, ALineReadBackFromTheCardIsTidied) {
  // The file is on the card: control characters go, newlines become spaces,
  // and a cut keeps whole characters.
  EXPECT_EQ(last_line::tidy("Line\none\x01 two\x7F."), "Line one two.");
  std::string longLine(last_line::MAX_BYTES - 1, 'a');
  longLine += "\xC3\xA9";  // a character across the cap
  EXPECT_EQ(last_line::tidy(longLine), std::string(last_line::MAX_BYTES - 1, 'a'));
}

TEST(LastLine, ADialogueTagStaysWithItsLine) {
  // A ? or ! with its closing quote, then a lowercase word, is not an end.
  EXPECT_EQ(last_line::lastSentence("He left. \xE2\x80\x9CWhere now?\xE2\x80\x9D she asked. And", 240),
            "\xE2\x80\x9CWhere now?\xE2\x80\x9D she asked.");
  EXPECT_EQ(last_line::lastSentence("Go. Stop! he cried.", 240), "Stop! he cried.");
  // A capital after it is a new sentence, as before.
  EXPECT_EQ(last_line::lastSentence("Where now? She did not know.", 240), "She did not know.");
}

TEST(TypographySample, EmptyAndBlankPagesLeaveTheTranslatedSampleInUse) {
  EXPECT_TRUE(typography_sample::paragraph({}).empty());
  EXPECT_TRUE(typography_sample::paragraph({{"  \t\n ", false, true, false}}).empty());
}

TEST(TypographySample, RejoinsSplitWordsAndFlattensParagraphsForThePreviewEngine) {
  EXPECT_EQ(typography_sample::paragraph(
                {{"read-", true, true, false}, {"ing", false, true, false}, {"again", false, true, true}}),
            "reading again");
}

TEST(TypographySample, InsertedSpacesCannotSplitTheLastCharacter) {
  const std::string first(typography_sample::MAX_BYTES - 2, 'a');
  EXPECT_EQ(typography_sample::paragraph({{first, false, false, false}, {"é", false, true, false}}), first);
}
