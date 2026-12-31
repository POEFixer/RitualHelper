# Changelog

## 1.7.1

- New: Defer by itself, under Clicking. A run starts without a press when a Favours window opens or is rerolled, once its rewards stand still and your mouse rests for a moment. It is off until you turn it on.
- It starts once per list of rewards: what the game refused is tried again only after a reroll or in a window you open again later. When you stop a run with the mouse, a right-click or Esc, nothing starts by itself until you open the window again.
- It never starts while the game's defer mode is already on, so rewards you select by hand stay selected, and not while the overlay menu is open or POEFixer itself uses the mouse.
- When the game refuses every reward, the message now also says that its defer mode is still on, and that Esc or the hourglass switches it off. Until then a left-click selects a reward instead of buying it.

## 1.7.0

- Built with the plugin SDK headers of POEFixer 438. Nothing changes in what the plugin does.

## 1.6.9

- DEFER pressed again after an interrupted run, or with rewards already selected by hand, no longer takes the selected rewards out again.
- DEFER says what the game really deferred, and why some rewards were not: not enough Tribute, the limit of deferred items, or an item too cheap to defer again.
- With too little Tribute the most valuable rewards are deferred first, no longer those in the top rows.
- The Ticked list no longer shows a unique's price for a base type such as Heavy Belt.
- A settings file that another program holds for a moment is no longer replaced by the defaults.

## 1.6.8

- New: Chaos Orbs under Defer by value, both for the Minimum value and for Show prices in. Chaos is now the default.
- A minimum value or a currency you had set stays as it was. If you never changed these settings, prices are now shown in Chaos; you can switch them back to Exalted.
- The line under the prices also gives the Chaos rate: 1 Divine in Chaos and in Exalted.
- With prices in Divine, an item too cheap for it shows its price in Chaos instead of "0.00 div", and the line under a small minimum value in Exalted gives it in Chaos instead of "0.00 Divine".
- A stack worth exactly the minimum value counts: ten Chaos Orbs could miss a minimum of 10 Chaos, because their market price moves slightly around 1.

## 1.6.7

- New: a hotkey for DEFER. Set it under Clicking > Defer hotkey (a key or an extra mouse button); while a Favours window is open it does what the button does, and the button shows the key.
- Fixed: DEFER could need a second press. Clicking the button could take the input focus from the game, and the plugin's first click was then spent on giving it back, so defer mode stayed off. The game now gets its focus back before the first click.
- A press counts when the mouse slips slightly off the button, a run waits until your hand rests after the click, and a small nudge of the mouse no longer stops it (a real movement still does).
- The cursor is put back only when the plugin has moved it, and never after you switched to another program.
- The button is redrawn: larger, with a thick bronze frame, the number of rewards on a badge, and clear hover and pressed looks. The progress of a run is a bar in its place, and messages have the same style.

## 1.6.6

- The item list has the uniques of Path of Exile 2 1.0 (such as Vow of Naoma and Molten Tenet).
- Uniques the game renamed go by their name in the game: The Biting Gale (was Kingsguard), Molten Tenet (Infernoclasp), Vow of Naoma (The Dancing Mirage), Reverie (Husk of Dreams), Pledge of Absolution (Aerisvane's Wings), Splinter of Lorrata and Horns of Brynden. What you had ticked under an old name stays ticked under the new one.
- Eshtera's Path, Safrin's Resolve, Zaida's Longevity and the renamed uniques have a price also on POEFixer 417 and older.

## 1.6.5

- Unique rewards have a price: it is shown on a highlighted unique in the Favours window and in the settings lists, and Defer by value counts it. With a Minimum value set, DEFER now also defers uniques worth at least that much. Before, a unique was deferred only when ticked by name.
- A rare reward never takes the price of a unique on the same base, and a unique the program cannot name gets no price instead of a guess.

## 1.6.4

- Fixed "Favours window found, but its buttons were not recognised": some Favours windows hide the button under the reward grid until defer mode is on (the hourglass shows a padlock there). DEFER now switches defer mode on by itself in such a window and defers the rewards as usual.
- The button under the reward grid is recognised by its game name in every game language: since Path of Exile 2 1.0 its text sits in a label inside the button, so it no longer has to be guessed by its place.
- The discovery dump shows the button's label, and also a button the game hides.

## 1.6.3

- Built with the current plugin SDK headers (desktop 398: Path of Exile 2 1.0). Nothing changes in what the plugin does.

## 1.6.2

- Built with the current plugin SDK headers (desktop 396: the Well of Souls offers; desktop 395: merchant tab listings and item granted skills). Nothing changes in what the plugin does.

## 1.6.1

- The defer hourglass is found at every screen size: it was missed at 1080p, 2160p and most other sizes, so DEFER asked to switch defer mode on by hand. DEFER switches it on by itself again.
- With POEFixer 365 or later the Favours window's buttons are found by the game's own element names, the same in every game language.
- DEFER checks defer mode again right after you press it: when defer mode was switched on by hand and went off at the press, DEFER switches it back on before clicking a reward (or stops without clicking one when the hourglass is not found). This fixes "Stopped: defer mode turned off".
- The DEFER button is never drawn over the game's hourglass or the reroll button; a long label at a large font size is drawn smaller.
- DEFER clicks nothing when the rewards changed around the press (a reroll or a refresh from the server) and asks you to press it again, instead of clicking where other rewards now are.
- A deferral that worked no longer ends with "Stopped: defer mode turned off" when the game leaves defer mode right after the confirming click.
- Safer clicking: a reward or the confirming button is clicked only right after the window was read again, so a refresh from the server that ends defer mode is seen before the click.
- The discovery dump lists each element's control name and the window's buttons found by name.

## 1.6.0

- Built with the current plugin SDK: a controller that is not XInput reports no port (-1) even when ready.

## 1.5.9

- Follows the program language (ten languages).
- DEFER works in every game language (POEFixer 371 and later): the game's own "Defer Item" text is recognised in the game language, and the other button under the reward grid is taken for "Offer Tribute".
- Rewards are matched to the item list and priced by their English name in every game language (POEFixer 371 and later), and unrevealed rewards are recognised in every game language.
- Diagnostics show the button's text as the game writes it.
- DEFER no longer waits in vain on a non-English client when a number or a short label sits just under the reward grid: the button found by its place is checked again until the game shows its "Defer Item" text on it.
- Rewards ticked in the open Favours window under the game's own names (as 1.5.8 asked on a non-English client) are highlighted and deferred again; unticking such a reward there clears both its English and its game name.
- A reward the program could not name yet (its item data still downloading) is named as soon as it can be, without reopening the Favours window.

## 1.5.8

- Works with the separate menu window (POEFixer 366): the host hands the plugin the right drawing context for its settings tab and for its overlay.

## 1.5.7

- Rebuilt with the updated plugin SDK headers (POEFixer 365 adds optional calls for UI control names, stash objects and tabs, wider entity scans and the host automation flag). No change in what the plugin does.

## 1.5.6

- The "?" next to a section title now sits in its own gap instead of on the section's line.
- The bottom of the settings tab names the plugin's original author, as in the other plugins maintained by POEFixer.

## 1.5.5

- Now part of POEFixer: prices come from the overlay's price service (Settings > Prices
  picks the league and source), so the plugin no longer downloads prices itself.
- The Favours window is found on its own, even when no other plugin is scanning
  inventories, and is read in the background: no more stutter while it is open.
- DEFER clicks the right places in windowed mode, stops when the window closes, the
  overlay menu opens, the mouse moves or Esc is pressed, and waits for defer mode to
  really be on.
- Values count the whole stack, and a plain base item no longer takes the price of a
  unique on the same base.
- New settings page: cards, a search over every item, a list of what you ticked, and
  ticking straight from the open Favours window. New: highlight colour and time per
  click.
- Highlights and labels scale with the font and stay readable on bright scenes.
- Removed: the plugin's own enable switch, league selector and price refresh options
  (the Plugins tab and Settings > Prices cover them). Your ticked items and other
  settings are kept.
- A damaged or locked settings file is no longer replaced by the defaults: it is kept
  (copied to settings.json.corrupt) until you change a setting.

## 1.5.4

Last release by the original author (https://github.com/omrfarukarpa/poefixer-ritual-helper).
