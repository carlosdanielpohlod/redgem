#pragma once

#include <imgui.h>

// The editor's colors: near-black neutral grays with a ruby accent, as the editor's design
// writes them (0xRRGGBB).
namespace redgem::ui::palette {

inline constexpr unsigned int kRedShift = 16;
inline constexpr unsigned int kGreenShift = 8;
inline constexpr unsigned int kChannelMask = 0xFFu;
inline constexpr float kChannelMax = 255.0f;

// A color written as 0xRRGGBB, with its opacity.
constexpr ImVec4 rgb(unsigned int hex, float alpha = 1.0f) {
  return ImVec4(static_cast<float>((hex >> kRedShift) & kChannelMask) / kChannelMax,
                static_cast<float>((hex >> kGreenShift) & kChannelMask) / kChannelMax,
                static_cast<float>(hex & kChannelMask) / kChannelMax, alpha);
}

inline constexpr ImVec4 kText = rgb(0xe8e6e7);
inline constexpr ImVec4 kTextBright = rgb(0xf7f3f4);
inline constexpr ImVec4 kTextDisabled = rgb(0x6f6f78);
inline constexpr ImVec4 kBackground = rgb(0x15161a);  // behind the panels
inline constexpr ImVec4 kWindow = rgb(0x17181c);      // the panels
inline constexpr ImVec4 kPanelDark = rgb(0x101114);   // the bars around them: menu, toolbar, rail, status
inline constexpr ImVec4 kPopup = rgb(0x1d1e23, 0.98f);
inline constexpr ImVec4 kBorder = rgb(0x26272d);
inline constexpr ImVec4 kFrame = rgb(0x1d1e23);
inline constexpr ImVec4 kFrameBorder = rgb(0x2e2f36);
inline constexpr ImVec4 kFrameHover = rgb(0x26272d);
inline constexpr ImVec4 kFrameActive = rgb(0x2e2f36);
inline constexpr ImVec4 kHeader = rgb(0x26272d);
inline constexpr ImVec4 kHeaderHover = rgb(0x2e2f36);
inline constexpr ImVec4 kBadge = rgb(0x3a3b42);
inline constexpr ImVec4 kAccent = rgb(0xf0375c);
inline constexpr ImVec4 kAccentHover = rgb(0xff5a74);
inline constexpr ImVec4 kAccentText = rgb(0xff8fa0);
inline constexpr ImVec4 kAccentDeep = rgb(0xc41e45);    // a button on a light background
inline constexpr ImVec4 kAccentTab = rgb(0x23141a);     // behind the chosen tab
inline constexpr ImVec4 kAccentRail = rgb(0x3a1420);    // behind the Agent's rail button while chosen
inline constexpr ImVec4 kAccentBorder = rgb(0x5a1f2f);  // around an accent button
inline constexpr ImVec4 kAccentSoft = rgb(0xf0375c, 0.35f);
inline constexpr ImVec4 kAccentFaint = rgb(0xf0375c, 0.18f);
inline constexpr ImVec4 kOnAccent = rgb(0xffffff);  // text on an accent fill
inline constexpr ImVec4 kTip = rgb(0xf7f3f4);       // a light callout over the dark editor
inline constexpr ImVec4 kTipTitle = rgb(0x1a1a1f);
inline constexpr ImVec4 kTipText = rgb(0x3b3a40);
inline constexpr ImVec4 kScrollbar = rgb(0x2e2f36);
inline constexpr ImVec4 kTransparent{0.0f, 0.0f, 0.0f, 0.0f};
inline constexpr ImVec4 kModalDim{0.0f, 0.0f, 0.0f, 0.55f};
inline constexpr ImVec4 kMuted = rgb(0x9a9aa3);
inline constexpr ImVec4 kError{1.0f, 0.42f, 0.42f, 1.0f};
inline constexpr ImVec4 kWarning{1.0f, 0.78f, 0.32f, 1.0f};
inline constexpr ImVec4 kSuccess{0.40f, 0.85f, 0.55f, 1.0f};
inline constexpr ImVec4 kSky{0.45f, 0.75f, 0.98f, 1.0f};
inline constexpr ImVec4 kLavender{0.73f, 0.62f, 0.98f, 1.0f};
inline constexpr ImVec4 kTeal{0.38f, 0.84f, 0.80f, 1.0f};
inline constexpr ImVec4 kOrange{0.98f, 0.62f, 0.38f, 1.0f};

// Ruby code in the script tabs, by what each word is.
inline constexpr ImVec4 kCodeKeyword = kAccentHover;
inline constexpr ImVec4 kCodeString = kSuccess;
inline constexpr ImVec4 kCodeInterpolation = kAccent;
inline constexpr ImVec4 kCodeSymbol = kSky;
inline constexpr ImVec4 kCodeRegex = kTeal;
inline constexpr ImVec4 kCodeComment = kTextDisabled;
inline constexpr ImVec4 kCodeNumber = kOrange;
inline constexpr ImVec4 kCodeConstant = kWarning;
inline constexpr ImVec4 kCodeVariable = kLavender;

}  // namespace redgem::ui::palette
