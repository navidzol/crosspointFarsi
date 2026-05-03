#pragma once

#include <cstdint>
#include <string>

/**
 * Lightweight Arabic/Persian text shaper for ESP32-C3.
 *
 * Converts base Arabic codepoints (U+0600-U+06FF) to their correct
 * contextual Presentation Forms-B codepoints (U+FE70-U+FEFF) based on
 * joining context. Also handles Lam-Alef mandatory ligatures.
 *
 * All tables are static constexpr (Flash-resident). Zero heap allocation.
 * Output is in VISUAL order (reversed) so GfxRenderer::drawText() can
 * render left-to-right without modification.
 */
namespace ArabicShaper {

/// Returns true if the codepoint is in the Arabic script range
inline bool isArabic(uint32_t cp) {
  return (cp >= 0x0600 && cp <= 0x06FF) || (cp >= 0xFB50 && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF);
}

/// Returns true if the codepoint is an Arabic combining mark (tashkeel/diacritic)
inline bool isArabicMark(uint32_t cp) {
  return (cp >= 0x0610 && cp <= 0x061A) || (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670 ||
         (cp >= 0x06D6 && cp <= 0x06ED);
}

/// Returns true if the codepoint is an Arabic/Persian LETTER (not digit or punctuation).
/// Used for visual-order reversal: digits and punctuation must not be reversed.
inline bool isArabicLetter(uint32_t cp) {
  if (!isArabic(cp)) return false;
  // Exclude Arabic-Indic digits (U+0660-0669) and Extended/Persian digits (U+06F0-06F9)
  if ((cp >= 0x0660 && cp <= 0x0669) || (cp >= 0x06F0 && cp <= 0x06F9)) return false;
  // Exclude Arabic punctuation and formatting characters (U+0600-061F minus marks)
  if (cp < 0x0620 && !isArabicMark(cp)) return false;
  return true;
}

/**
 * Shape an Arabic/Persian text string.
 * Input: UTF-8 string in logical order (as stored in EPUB).
 * Output: UTF-8 string with presentation form codepoints in VISUAL order
 *         (rightmost character first), ready for left-to-right rendering.
 */
std::string shape(const std::string& input);

/**
 * Check if a string contains any Arabic/Persian characters.
 * Used to decide whether shaping is needed.
 */
bool containsArabic(const char* text, int len);

}  // namespace ArabicShaper
