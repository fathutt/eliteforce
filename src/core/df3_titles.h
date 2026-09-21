#pragma once

/*
===============================================================================

WHAT THIS ENGINE CALLS THE TWO GAMES, IN ONE PLACE

Six files said "Jedi Outcast" or "Jedi Academy" in a string a player reads - the
window title, the console title, the status line, the save-game mismatch
message, the startup log, and the launcher's list of what it found on disk - and
each said it in its own literal. A rename touched six files and missed however
many the grep did not turn up, which is what happened the first time.

The names themselves are the series name and not the retail one. "Dark Forces
III: Jedi Outcast" and "Dark Forces: Jedi Academy": one series across both, with
Academy carrying no numeral because it is an add-on rather than an entry in the
main line, and that asymmetry is deliberate.

There is no "DF3:" in front of either. The engine's own name belongs in the
version string, where it says which build this is; in a window title it is a
prefix on every window and tells the player nothing about which game they
opened.

What is NOT renamed here, and the distinction is worth keeping:
identification of the RETAIL ASSETS on disk. "the assets carry Jedi Academy's
head-up display", "no installation of Jedi Academy or Jedi Outcast was found" -
those are statements about a directory the player has, and the directory is
labelled with the retail name. Renaming those would send a player looking for a
folder that is not what any shop called it.

===============================================================================
*/

#define DF3_TITLE_OUTCAST	"Dark Forces III: Jedi Outcast"
#define DF3_TITLE_ACADEMY	"Dark Forces: Jedi Academy"
