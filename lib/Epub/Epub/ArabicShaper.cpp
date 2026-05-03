#include "ArabicShaper.h"

#include <Utf8.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace ArabicShaper {
namespace {

// Joining types for Arabic characters
enum JoinType : uint8_t {
  U = 0,  // Non-joining
  R = 1,  // Right-joining (connects to right only: alef, dal, ra, waw, etc.)
  D = 2,  // Dual-joining (connects both sides: most letters)
  T = 3,  // Transparent (combining marks - ignored for joining)
  C = 4,  // Join-causing (e.g. ZWJ)
};

// Joining type lookup for U+0620-U+06FF (indices 0x20..0xFF relative to 0x0600)
// Characters below 0x0620 are mostly non-joining (punctuation, digits, etc.)
// clang-format off
static constexpr uint8_t joinTypeTable[] = {
  // 0x0620-0x062F
  //          Hamz Amd  Ahz  Whz  Ahb  Yhz  Alef Ba   TaM  Ta   Tha  Jim  Hah  Kha  Dal
  D, U, R, R, R, R, D, R, D, R, D, D, D, D, D, R,
  // 0x0630-0x063F
  R, R, R, D, D, D, D, D, D, D, D, U, U, U, U, U,
  // 0x0640-0x064F
  //Tatw Fa   Qaf  Kaf  Lam  Mim  Nun  Ha   Waw  AlMk Yeh  FatN DamN KasN Fat  Dam
  C, D, D, D, D, D, D, D, R, D, D, T, T, T, T, T,
  // 0x0650-0x065F
  T, T, T, T, T, T, T, T, T, T, T, T, T, T, T, T,
  // 0x0660-0x066F
  U, U, U, U, U, U, U, U, U, U, U, U, U, U, D, D,
  // 0x0670-0x067F
  T, R, R, R, U, U, U, U, D, D, D, D, D, R, D, D,
  // 0x0680-0x068F
  D, D, D, D, D, D, D, D, R, R, R, R, R, R, R, R,
  // 0x0690-0x069F
  R, R, R, R, R, R, R, R, R, R, D, D, D, D, D, D,
  // 0x06A0-0x06AF
  D, D, D, D, D, D, D, D, D, D, D, D, D, D, D, D,
  // 0x06B0-0x06BF
  D, D, D, D, D, D, D, D, D, D, D, D, D, D, D, D,
  // 0x06C0-0x06CF
  R, D, R, R, R, R, R, R, R, R, R, R, D, R, D, R,
  // 0x06D0-0x06DF
  D, D, R, R, U, R, T, T, T, T, T, T, T, T, T, T,
  // 0x06E0-0x06EF
  T, T, T, T, T, U, U, T, T, U, T, T, T, T, R, D,
  // 0x06F0-0x06FF
  U, U, U, U, U, U, U, U, U, U, D, D, D, U, U, U,
};
// clang-format on

static JoinType getJoinType(uint32_t cp) {
  // ZWJ (Zero Width Joiner) - join-causing
  if (cp == 0x200D) return C;
  // ZWNJ (Zero Width Non-Joiner) - non-joining
  if (cp == 0x200C) return U;
  // Tashkeel and Arabic combining marks
  if (isArabicMark(cp)) return T;
  // Main Arabic block
  if (cp >= 0x0620 && cp <= 0x06FF) return static_cast<JoinType>(joinTypeTable[cp - 0x0620]);
  // Characters 0x0600-0x061F are non-joining (Arabic punctuation, digits, etc.)
  if (cp >= 0x0600 && cp < 0x0620) return U;
  return U;
}

// Presentation form positions
enum FormPos { ISOLATED = 0, FINAL = 1, INITIAL = 2, MEDIAL = 3 };

// Mapping from base Arabic codepoint to Presentation Forms-B codepoints
// Each entry: { base, isolated, final, initial, medial }
// A value of 0 means "form not available" (use isolated fallback)
struct FormEntry {
  uint16_t base;
  uint16_t forms[4];  // [isolated, final, initial, medial]
};

// clang-format off
static constexpr FormEntry formTable[] = {
  // Standard Arabic letters
  {0x0621, {0xFE80, 0, 0, 0}},              // Hamza (non-joining)
  {0x0622, {0xFE81, 0xFE82, 0, 0}},          // Alef with Madda
  {0x0623, {0xFE83, 0xFE84, 0, 0}},          // Alef with Hamza above
  {0x0624, {0xFE85, 0xFE86, 0, 0}},          // Waw with Hamza
  {0x0625, {0xFE87, 0xFE88, 0, 0}},          // Alef with Hamza below
  {0x0626, {0xFE89, 0xFE8A, 0xFE8B, 0xFE8C}}, // Yeh with Hamza
  {0x0627, {0xFE8D, 0xFE8E, 0, 0}},          // Alef
  {0x0628, {0xFE8F, 0xFE90, 0xFE91, 0xFE92}}, // Beh
  {0x0629, {0xFE93, 0xFE94, 0, 0}},          // Teh Marbuta
  {0x062A, {0xFE95, 0xFE96, 0xFE97, 0xFE98}}, // Teh
  {0x062B, {0xFE99, 0xFE9A, 0xFE9B, 0xFE9C}}, // Theh
  {0x062C, {0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0}}, // Jeem
  {0x062D, {0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4}}, // Hah
  {0x062E, {0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8}}, // Khah
  {0x062F, {0xFEA9, 0xFEAA, 0, 0}},          // Dal
  {0x0630, {0xFEAB, 0xFEAC, 0, 0}},          // Thal
  {0x0631, {0xFEAD, 0xFEAE, 0, 0}},          // Reh
  {0x0632, {0xFEAF, 0xFEB0, 0, 0}},          // Zain
  {0x0633, {0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4}}, // Seen
  {0x0634, {0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8}}, // Sheen
  {0x0635, {0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC}}, // Sad
  {0x0636, {0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0}}, // Dad
  {0x0637, {0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4}}, // Tah
  {0x0638, {0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8}}, // Zah
  {0x0639, {0xFEC9, 0xFECA, 0xFECB, 0xFECC}}, // Ain
  {0x063A, {0xFECD, 0xFECE, 0xFECF, 0xFED0}}, // Ghain
  {0x0641, {0xFED1, 0xFED2, 0xFED3, 0xFED4}}, // Feh
  {0x0642, {0xFED5, 0xFED6, 0xFED7, 0xFED8}}, // Qaf
  {0x0643, {0xFED9, 0xFEDA, 0xFEDB, 0xFEDC}}, // Kaf
  {0x0644, {0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0}}, // Lam
  {0x0645, {0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4}}, // Meem
  {0x0646, {0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8}}, // Noon
  {0x0647, {0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC}}, // Heh
  {0x0648, {0xFEED, 0xFEEE, 0, 0}},          // Waw
  {0x0649, {0xFEEF, 0xFEF0, 0, 0}},          // Alef Maksura
  {0x064A, {0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4}}, // Yeh

  // Persian-specific characters (Presentation Forms-A / extended PF-B)
  {0x067E, {0xFB56, 0xFB57, 0xFB58, 0xFB59}}, // Peh
  {0x0686, {0xFB7A, 0xFB7B, 0xFB7C, 0xFB7D}}, // Tcheh (Che)
  {0x0698, {0xFB8A, 0xFB8B, 0, 0}},          // Jeh (Zhe) - right-joining
  {0x06A9, {0xFB8E, 0xFB8F, 0xFB90, 0xFB91}}, // Keheh (Persian Kaf)
  {0x06AF, {0xFB92, 0xFB93, 0xFB94, 0xFB95}}, // Gaf
  {0x06CC, {0xFBFC, 0xFBFD, 0xFBFE, 0xFBFF}}, // Farsi Yeh

  // Additional characters used in Persian/Arabic texts
  {0x0640, {0x0640, 0x0640, 0x0640, 0x0640}}, // Tatweel (kashida) - always same
  {0x06C0, {0xFBA4, 0xFBA5, 0, 0}},          // Heh with Yeh above
  {0x06D2, {0xFBAE, 0xFBAF, 0, 0}},          // Yeh Barree (Urdu)
};
// clang-format on

static constexpr int FORM_TABLE_SIZE = sizeof(formTable) / sizeof(formTable[0]);

static const FormEntry* findFormEntry(uint16_t base) {
  for (int i = 0; i < FORM_TABLE_SIZE; i++) {
    if (formTable[i].base == base) return &formTable[i];
  }
  return nullptr;
}

// Lam-Alef ligature forms
struct LamAlefEntry {
  uint16_t alef;      // Alef variant
  uint16_t isolated;  // Lam-Alef isolated
  uint16_t final_;    // Lam-Alef final
};

static constexpr LamAlefEntry lamAlefTable[] = {
    {0x0622, 0xFEF5, 0xFEF6},  // Lam + Alef with Madda
    {0x0623, 0xFEF7, 0xFEF8},  // Lam + Alef with Hamza above
    {0x0625, 0xFEF9, 0xFEFA},  // Lam + Alef with Hamza below
    {0x0627, 0xFEFB, 0xFEFC},  // Lam + Alef
};

static uint16_t getLamAlefForm(uint16_t alefCp, bool hasRightJoin) {
  for (const auto& entry : lamAlefTable) {
    if (entry.alef == alefCp) {
      return hasRightJoin ? entry.final_ : entry.isolated;
    }
  }
  return 0;
}

// Encode a single codepoint as UTF-8 and append to string
static void appendUtf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

// Parse all codepoints from a UTF-8 string
static std::vector<uint32_t> parseCodepoints(const std::string& input) {
  std::vector<uint32_t> cps;
  cps.reserve(input.size());  // Over-reserve but safe
  const auto* ptr = reinterpret_cast<const unsigned char*>(input.c_str());
  while (*ptr) {
    uint32_t cp = utf8NextCodepoint(&ptr);
    if (cp != 0) cps.push_back(cp);
  }
  return cps;
}

}  // anonymous namespace

bool containsArabic(const char* text, int len) {
  const auto* ptr = reinterpret_cast<const unsigned char*>(text);
  const auto* end = ptr + len;
  while (ptr < end && *ptr) {
    uint32_t cp = utf8NextCodepoint(&ptr);
    if (isArabic(cp)) return true;
  }
  return false;
}

std::string shape(const std::string& input) {
  auto cps = parseCodepoints(input);
  const int n = static_cast<int>(cps.size());
  if (n == 0) return input;

  // Build shaped codepoint array
  std::vector<uint32_t> shaped;
  shaped.reserve(n);

  for (int i = 0; i < n; i++) {
    uint32_t cp = cps[i];
    JoinType jt = getJoinType(cp);

    // Pass through non-Arabic and transparent characters
    if (jt == U || jt == T || jt == C) {
      shaped.push_back(cp);
      continue;
    }

    // Check for Lam-Alef ligature: if current is Lam (0x0644) and next non-transparent is an Alef variant
    if (cp == 0x0644) {
      // Find next non-transparent character
      int nextIdx = i + 1;
      while (nextIdx < n && getJoinType(cps[nextIdx]) == T) nextIdx++;

      if (nextIdx < n) {
        uint32_t nextCp = cps[nextIdx];
        // Check if it's an Alef variant
        bool hasRightJoin = false;
        // Look left (previous non-transparent) to see if Lam connects on its right
        int prevIdx = i - 1;
        while (prevIdx >= 0 && getJoinType(cps[prevIdx]) == T) prevIdx--;
        if (prevIdx >= 0) {
          JoinType prevJt = getJoinType(cps[prevIdx]);
          hasRightJoin = (prevJt == D || prevJt == C);
        }

        uint16_t lamAlef = getLamAlefForm(static_cast<uint16_t>(nextCp), hasRightJoin);
        if (lamAlef != 0) {
          shaped.push_back(lamAlef);
          // Copy any transparent marks between Lam and Alef
          for (int j = i + 1; j < nextIdx; j++) {
            shaped.push_back(cps[j]);
          }
          i = nextIdx;  // Skip the Alef (loop will increment i)
          continue;
        }
      }
    }

    // Standard contextual shaping
    // Find previous non-transparent joining character
    int prevIdx = i - 1;
    while (prevIdx >= 0 && getJoinType(cps[prevIdx]) == T) prevIdx--;

    // Find next non-transparent joining character
    int nextIdx = i + 1;
    while (nextIdx < n && getJoinType(cps[nextIdx]) == T) nextIdx++;

    // Determine if we connect on each side
    bool connectsRight = false;  // Connects to the character before us (to the right visually)
    bool connectsLeft = false;   // Connects to the character after us (to the left visually)

    if (prevIdx >= 0) {
      JoinType prevJt = getJoinType(cps[prevIdx]);
      // We connect on the right if the previous char can connect to us (D or C)
      connectsRight = (prevJt == D || prevJt == C);
    }

    if (nextIdx < n) {
      JoinType nextJt = getJoinType(cps[nextIdx]);
      // We connect on the left if we're dual-joining and the next char can join (D, R, or C)
      if (jt == D) {
        connectsLeft = (nextJt == D || nextJt == R || nextJt == C);
      }
      // Right-joining characters never connect on the left
    }

    // Select form
    FormPos pos;
    if (connectsRight && connectsLeft) {
      pos = MEDIAL;
    } else if (connectsRight) {
      pos = FINAL;
    } else if (connectsLeft) {
      pos = INITIAL;
    } else {
      pos = ISOLATED;
    }

    // Look up presentation form
    const FormEntry* entry = findFormEntry(static_cast<uint16_t>(cp));
    if (entry && entry->forms[pos] != 0) {
      shaped.push_back(entry->forms[pos]);
    } else if (entry && entry->forms[ISOLATED] != 0) {
      // Fallback to isolated form
      shaped.push_back(entry->forms[ISOLATED]);
    } else {
      // No mapping found, keep original
      shaped.push_back(cp);
    }
  }

  // Strip zero-width control characters (ZWNJ/ZWJ) — they've served their shaping
  // purpose and have no glyph in the font.  Also strip LRM/RLM directional marks.
  std::vector<uint32_t> cleaned;
  cleaned.reserve(shaped.size());
  for (uint32_t cp : shaped) {
    if (cp != 0x200C && cp != 0x200D && cp != 0x200E && cp != 0x200F) {
      cleaned.push_back(cp);
    }
  }

  const int sz = static_cast<int>(cleaned.size());

  // Build character groups: each group is (base + following combining marks).
  // Groups are the atomic unit for reversal — marks always stay with their base.
  struct CharGroup {
    int start;
    int end;  // exclusive
  };
  std::vector<CharGroup> groups;
  groups.reserve(sz);
  {
    int g = 0;
    while (g < sz) {
      int gStart = g;
      g++;
      while (g < sz && isArabicMark(cleaned[g])) g++;
      groups.push_back({gStart, g});
    }
  }

  const int groupCount = static_cast<int>(groups.size());

  // Classify each group as LTR or RTL.  LTR = Latin letters, ASCII digits,
  // Arabic-Indic digits (0x0660-0x0669, 0x06F0-0x06F9).
  // RTL = Arabic/Persian letters, Arabic punctuation embedded in Arabic context.
  // Neutral = punctuation, symbols — inherits direction from surrounding context.
  enum Dir : uint8_t { DIR_LTR, DIR_RTL, DIR_NEUTRAL };
  std::vector<Dir> groupDir(groupCount);
  for (int gi = 0; gi < groupCount; gi++) {
    uint32_t cp = cleaned[groups[gi].start];
    if (isArabicLetter(cp) || isArabicMark(cp)) {
      groupDir[gi] = DIR_RTL;
    } else if ((cp >= 0x0041 && cp <= 0x005A) || (cp >= 0x0061 && cp <= 0x007A) ||  // ASCII Latin
               (cp >= 0x00C0 && cp <= 0x024F) ||                                     // Extended Latin
               (cp >= 0x0030 && cp <= 0x0039) ||                                     // ASCII digits
               (cp >= 0x0660 && cp <= 0x0669) ||                                     // Arabic-Indic digits
               (cp >= 0x06F0 && cp <= 0x06F9) ||                                     // Extended digits
               (cp >= 0x0400 && cp <= 0x04FF)) {                                     // Cyrillic
      groupDir[gi] = DIR_LTR;
    } else {
      groupDir[gi] = DIR_NEUTRAL;
    }
  }

  // Resolve neutrals: inherit direction from surrounding strong characters.
  // In an RTL context (this function is only called for Arabic words),
  // neutrals default to RTL.
  for (int gi = 0; gi < groupCount; gi++) {
    if (groupDir[gi] != DIR_NEUTRAL) continue;
    // Look for adjacent strong direction
    Dir prevStrong = DIR_RTL;  // default RTL context
    for (int p = gi - 1; p >= 0; p--) {
      if (groupDir[p] != DIR_NEUTRAL) {
        prevStrong = groupDir[p];
        break;
      }
    }
    Dir nextStrong = DIR_RTL;  // default RTL context
    for (int nx = gi + 1; nx < groupCount; nx++) {
      if (groupDir[nx] != DIR_NEUTRAL) {
        nextStrong = groupDir[nx];
        break;
      }
    }
    // If both neighbors agree, neutral takes that direction.
    // Otherwise, RTL wins (we're in an Arabic word).
    groupDir[gi] = (prevStrong == nextStrong) ? prevStrong : DIR_RTL;
  }

  // Reverse the entire word at the group level (RTL base direction),
  // then un-reverse consecutive LTR group runs so digits/Latin stay in order.
  std::vector<int> visualGroupOrder(groupCount);
  for (int i = 0; i < groupCount; i++) visualGroupOrder[i] = i;
  // Reverse all
  std::reverse(visualGroupOrder.begin(), visualGroupOrder.end());
  // Un-reverse LTR runs
  {
    int i = 0;
    while (i < groupCount) {
      if (groupDir[visualGroupOrder[i]] == DIR_LTR) {
        int runStart = i;
        while (i < groupCount && groupDir[visualGroupOrder[i]] == DIR_LTR) i++;
        if (i - runStart > 1) {
          std::reverse(visualGroupOrder.begin() + runStart, visualGroupOrder.begin() + i);
        }
      } else {
        i++;
      }
    }
  }

  // Emit in visual order, applying BiDi bracket mirroring for RTL groups
  std::string result;
  result.reserve(input.size() + 16);
  for (int vi = 0; vi < groupCount; vi++) {
    int gi = visualGroupOrder[vi];
    for (int j = groups[gi].start; j < groups[gi].end; j++) {
      uint32_t ch = cleaned[j];
      // Mirror paired punctuation in RTL groups
      if (groupDir[gi] == DIR_RTL) {
        switch (ch) {
          case '(':  ch = ')'; break;
          case ')':  ch = '('; break;
          case '[':  ch = ']'; break;
          case ']':  ch = '['; break;
          case '{':  ch = '}'; break;
          case '}':  ch = '{'; break;
          case 0x00AB: ch = 0x00BB; break;  // « → »
          case 0x00BB: ch = 0x00AB; break;  // » → «
          default: break;
        }
      }
      appendUtf8(result, ch);
    }
  }

  return result;
}

}  // namespace ArabicShaper
