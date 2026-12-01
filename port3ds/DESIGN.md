# Super Mario 64 DS HD — UI Design Direction (`port3ds/DESIGN.md`)

> Antislop mode: `during (session override)`
> Dials: **ENERGY 2 (Balanced)** / **RHYTHM 2 (Consistent with intentional breaks)** / **MOTION 2 (Smooth spring-damped transitions)**

## Visual Identity: Mushroom Kingdom Storybook (DS-3DS Native)
- **Core Palette (3 core + 1 accent)**:
  - Warm Parchment Surface: `#F6EFE0` (high-readability card/sheet base, evokes DS/3DS Nintendo manual & Toad house warmth)
  - Deep Castle Stone: `#2A2320` (top/bottom header bars and dark ink `#1F1A17`, >11:1 contrast on parchment)
  - Mario Red Focus Ribbon: `#C82820` (active row indicator + primary action button, >5.2:1 contrast with white text `#FFFFFF`)
  - Single Gold Star Accent: `#E8B923` (used strictly for active Star/value markers and selected tab underline)
  - Muted Slate Ink: `#5E544C` (secondary helper descriptions & disabled-reason text, >5.5:1 contrast on parchment)

## R-31 Written Justifications
1. **Why Warm Parchment + Castle Stone**: Distinguishes the 3DS HD Settings & Boot screens from generic dark-neon AI menus while guaranteeing >4.5:1 WCAG AA contrast on both backlit 3DS TN/IPS panels and Azahar.
2. **Why Mario Red Focus Ribbon**: Provides an unmistakable spatial focus indicator (R-32) operable with D-Pad, Circle Pad, and Touch without relying on glow spam.
3. **Why Single Gold Star Accent**: Concentrates attention on the current numeric/enum setting value and Power Star progression rather than scattering accent colors across every widget.
4. **Why Smooth Spring-Damped Scrolling**: Gives tactile 60Hz feedback when navigating settings rows on the 400x240 Top Screen, with a proportional scrollbar thumb showing exact viewport position.
5. **Why Explicit Disabled Reasons on 3D Depth**: When Anti-Aliasing (2x/4x) is active or hardware is 2DS/N2DSXL, `3D Depth` renders dimmed with an explicit one-line reason (`Disabled (2DS hardware)` or `Disabled while Anti-Aliasing is active`) instead of silently failing (C-4, R-27).
6. **Why Zero Em-Dashes & Zero Dead Controls**: All UI labels and helper lines use colons/parentheses instead of em-dashes (R-02), and every visible control executes real live engine behavior (R-26).
