# Career Title Colors

A BakkesMod plugin for the RL Career Hub **Career Mode Modifier**. The hub shows career titles under players' names on
the scoreboard, but it cannot colour them. This plugin colours the titles listed in a small text file, which the Modifier
writes, so new coloured titles need no plugin change.

## The file

`%APPDATA%\bakkesmod\bakkesmod\data\rlcareermode\title-colors.txt`, one rule a line, separated by tabs:

```
// notes start with //
Grand Slam Champion	#FFB3CF	#E8457A
Player of the Year	#FFEB5C	#FFA300	66 FFD23EC97400,FFDD4DE49217,FFFFFFFFB52E
```

The 4th column is optional and animates the title: milliseconds a frame, then the frames (text colour and glow colour in
one word, no `#`), played over and over. A line with a 4th column that cannot be read stays still in its two colours.

Each player's title text comes from the hub's `titles.txt` in the same folder (by player: `@you` for you, else the
name in a-z 0-9). A title that contains the first column (upper or lower case) gets the text colour and the glow colour (`#RRGGBB`).
The first matching line wins. The file is read again when it changes.

## Console

- `titlecolors_dump`: logs every scoreboard title once, and whether it was coloured.
- `titlecolors_reload`: reads the file again now.

## How

Four times a second while the game draws its HUD, every scoreboard row whose title matches a rule gets its colours set
through the row's data store, the way the game sets them. Animated titles get their next frame about
fifteen times a second. The code that reaches into the game is in `src/ue.cpp`; every
read is guarded, and after a Rocket League update that moves things the plugin logs that it is off instead of crashing.

MIT licence (see LICENSE). Built with the BakkesMod SDK.
