# Clerk Shop

Buy everything a clothing store sells from one spot: the clerk.

Normally you have to walk to every rack to see what a store has. With this mod you walk up to the clerk, press the button, and the store's own menu opens with everything on one list, with the usual pictures, prices and try-on preview.

## Features

- The whole store in one menu, opened at the clerk
- Works in clothing stores and shoe stores
- Works next to [ExtendedShops](https://github.com/iMex6K/ExtendedShops): the clerk shows a list of the store's sections, and each one opens in full
- Only the store's own staff can open the menu, not the customers
- Only sells what that store really has on its racks
- Alone, you get one prompt: **ALL CLOTHING**
- With both characters in the store, you get two, **Triangle** and **Square**: one for each character's clothes
- The normal racks keep working as before
- The backslash key (`\`) opens the menu from anywhere in the store, in case the prompt does not show

## Requirements

- [VISE](https://github.com/letilav0/VISE) (made with 0.9.9)
- Game build 1.0.2.1. On any other build the mod turns itself off.
- Story mode only

## Install

1. Close the game.
2. Download `Clerk-Shop-0.7.3.zip` from [Releases](../../releases).
3. Extract it into the folder where VISE is installed. For larp-more-better, that is the `bin` folder. The files should land here:
   - `plugins/clerk_shop.asi`
   - `plugins/clerk_shop_racks.txt`
   - `scripts/clerk_shop.luau`
4. Start the game and visit a clothing store.

## With ExtendedShops

[ExtendedShops](https://github.com/iMex6K/ExtendedShops) puts thousands of extra clothes on the racks, more than the game can load in one menu. So with both mods installed, the clerk works in two steps:

1. Press the button at the clerk. A list of the store's sections opens.
2. Scroll up or down, pick a section, and it opens with everything in it, including the clothes [ExtendedShops](https://github.com/iMex6K/ExtendedShops) adds.

When you back out of a section you are in the store again. Ask the clerk again and the list opens on the next section.

- If you would rather get the list back by itself after each section, set `LIST_COMES_BACK` to `true` at the top of `scripts/clerk_shop.luau`.
- The list is VISE's list menu. With an older VISE that does not have it, the clerk's prompt names one section at a time instead, and **Square** or the D-pad (left / right) moves to the next one.

Without [ExtendedShops](https://github.com/iMex6K/ExtendedShops) nothing changes: one menu with the whole store.

## Good to know

- The mod reads each store's own list of racks when the store loads, so the clerk should have everything on your first visit. If a list cannot be read, the clerk sells from the racks you have walked past, and the mod remembers them.
- To use another key than backslash, change `BACKUP_KEY` at the top of `scripts/clerk_shop.luau`.
- When you update, keep your own `clerk_shop_racks.txt` so the stores you visited stay remembered.
- If another mod makes a store sell more than 150 items and [ExtendedShops](https://github.com/iMex6K/ExtendedShops) is not installed, the clerk's one menu shows the first 90, shared out over the sections. The rest is at the racks.

## Uninstall

Delete the three files listed above.

## Problems

Open an issue and attach the lines from `vise.log` that contain `clerk_shop`. Say which store you were in, whether both characters were there, and which other mods you use.

## Build it yourself

You need Visual Studio with the C++ build tools. Run `build.bat`: it builds the plugin into `build/` and runs the tests.

## Credits

- [VISE](https://github.com/letilav0/VISE) by letilav0 (MIT), which this mod runs on
- Made with the help of Claude

This is an unofficial fan-made mod. It contains no game files.

## License

MIT, see [LICENSE](LICENSE).
