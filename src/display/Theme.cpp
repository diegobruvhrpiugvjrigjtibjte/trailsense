#include "display/Theme.h"

namespace ts {
namespace display {
namespace {

/// Default dark theme. Backgrounds are not pure black: a slight lift stops the
/// IPS panel's black smear from making thin lines disappear.
const Palette kDark = {
    /* background    */ rgb565(10, 12, 16),
    /* surface       */ rgb565(24, 28, 36),
    /* surfaceAlt    */ rgb565(32, 37, 47),
    /* border        */ rgb565(56, 63, 78),
    /* textPrimary   */ rgb565(236, 240, 246),
    /* textSecondary */ rgb565(150, 160, 176),
    /* textDisabled  */ rgb565(88, 96, 110),
    /* accent        */ rgb565(0, 190, 255),
    /* accentDim     */ rgb565(0, 96, 132),
    /* success       */ rgb565(60, 214, 120),
    /* warning       */ rgb565(255, 176, 32),
    /* danger        */ rgb565(255, 82, 72),
    /* info          */ rgb565(126, 160, 255),
    /* track         */ rgb565(0, 210, 255),
    /* trackFuture   */ rgb565(120, 130, 150),
    /* marker        */ rgb565(255, 214, 64),
    /* cursor        */ rgb565(255, 255, 255),
    /* graphLine     */ rgb565(0, 220, 190),
    /* graphGrid     */ rgb565(44, 50, 62),
    /* statusBarBg   */ rgb565(18, 21, 27),
};

/// Night mode: red only. Blue and green are suppressed almost entirely so the
/// screen does not destroy dark adaptation on a night walk.
const Palette kNight = {
    /* background    */ rgb565(8, 0, 0),
    /* surface       */ rgb565(28, 0, 0),
    /* surfaceAlt    */ rgb565(40, 0, 0),
    /* border        */ rgb565(90, 8, 8),
    /* textPrimary   */ rgb565(255, 70, 50),
    /* textSecondary */ rgb565(170, 40, 30),
    /* textDisabled  */ rgb565(90, 20, 16),
    /* accent        */ rgb565(255, 110, 60),
    /* accentDim     */ rgb565(120, 40, 20),
    /* success       */ rgb565(220, 90, 40),
    /* warning       */ rgb565(255, 130, 40),
    /* danger        */ rgb565(255, 40, 30),
    /* info          */ rgb565(200, 70, 50),
    /* track         */ rgb565(255, 90, 50),
    /* trackFuture   */ rgb565(120, 40, 30),
    /* marker        */ rgb565(255, 150, 60),
    /* cursor        */ rgb565(255, 190, 160),
    /* graphLine     */ rgb565(255, 100, 50),
    /* graphGrid     */ rgb565(60, 10, 8),
    /* statusBarBg   */ rgb565(16, 0, 0),
};

/// Maximum legibility in direct sunlight: pure white on pure black.
const Palette kHighContrast = {
    /* background    */ rgb565(0, 0, 0),
    /* surface       */ rgb565(0, 0, 0),
    /* surfaceAlt    */ rgb565(24, 24, 24),
    /* border        */ rgb565(255, 255, 255),
    /* textPrimary   */ rgb565(255, 255, 255),
    /* textSecondary */ rgb565(200, 200, 200),
    /* textDisabled  */ rgb565(110, 110, 110),
    /* accent        */ rgb565(255, 255, 0),
    /* accentDim     */ rgb565(128, 128, 0),
    /* success       */ rgb565(0, 255, 0),
    /* warning       */ rgb565(255, 200, 0),
    /* danger        */ rgb565(255, 0, 0),
    /* info          */ rgb565(0, 255, 255),
    /* track         */ rgb565(0, 255, 255),
    /* trackFuture   */ rgb565(160, 160, 160),
    /* marker        */ rgb565(255, 255, 0),
    /* cursor        */ rgb565(255, 255, 255),
    /* graphLine     */ rgb565(0, 255, 255),
    /* graphGrid     */ rgb565(80, 80, 80),
    /* statusBarBg   */ rgb565(0, 0, 0),
};

ThemeMode g_mode = ThemeMode::Dark;

}  // namespace

const Palette& palette(ThemeMode mode) {
    switch (mode) {
        case ThemeMode::Night:        return kNight;
        case ThemeMode::HighContrast: return kHighContrast;
        case ThemeMode::Dark:
        default:                      return kDark;
    }
}

const Palette& theme() {
    return palette(g_mode);
}

void setThemeMode(ThemeMode mode) {
    g_mode = mode;
}

ThemeMode themeMode() {
    return g_mode;
}

const char* themeModeName(ThemeMode mode) {
    switch (mode) {
        case ThemeMode::Night:        return "Notte";
        case ThemeMode::HighContrast: return "Contrasto";
        case ThemeMode::Dark:
        default:                      return "Scuro";
    }
}

}  // namespace display
}  // namespace ts
