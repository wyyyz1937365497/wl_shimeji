#pragma once

#include <QColor>
#include <QString>

namespace NoctaliaTheme {

// Noctalia Shell (M3 Fruit Salad Dark) palette
inline constexpr const char *Bg               = "#130f14";
inline constexpr const char *Surface          = "#19141b";
inline constexpr const char *SurfaceContainer = "#211a24";
inline constexpr const char *SurfaceHover     = "#2c2330";
inline constexpr const char *Border           = "#342a3b";
inline constexpr const char *BorderSubtle     = "#261e2c";

inline constexpr const char *Primary          = "#d6b4fc";
inline constexpr const char *PrimaryHover     = "#e3caff";
inline constexpr const char *OnPrimary        = "#221430";
inline constexpr const char *PrimaryContainer = "#4a3563";
inline constexpr const char *SwitchTrackOn    = "#8c61c2";
inline constexpr const char *SwitchTrackOff   = "#3a2f42";

inline constexpr const char *TextPrimary      = "#f2eaf7";
inline constexpr const char *TextSecondary    = "#9f92a8";
inline constexpr const char *Danger           = "#f28b9f";
inline constexpr const char *Success          = "#a8e6b8";

inline QColor bgColor(int alpha = 242)      { return QColor(23, 18, 26, alpha); }
inline QColor borderColor(int alpha = 190)  { return QColor(62, 50, 72, alpha); }
inline QColor primaryColor()                { return QColor(214, 180, 252); }
inline QColor successColor()                { return QColor(168, 230, 184); }

} // namespace NoctaliaTheme
