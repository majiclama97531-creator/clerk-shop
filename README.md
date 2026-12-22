# Clerk Shop

Buy everything a clothing store sells from one spot: the clerk.

Normally you have to walk to every rack to see what a store has. With this mod you walk up to the clerk, press the button, and the store's own menu opens with everything on one list, with the usual pictures, prices and try-on preview.

## Features

- The whole store in one menu, opened at the clerk
- Works in clothing stores and shoe stores
- Only sells what that store really has on its racks
- Alone, you get one prompt: **ALL CLOTHING**
- With both characters in the store, you get two, **Triangle** and **Square**: one for each character's clothes
- The normal racks keep working as before
- The backslash key (`\`) opens the menu from anywhere in the store, in case the prompt does not show

## Requirements

- [VISE](https://github.com/letilav0/VISE) (made with 0.9.5)
- Game build 1.0.2.1. On any other build the mod turns itself off.
- Story mode only

## Install

1. Close the game.
2. Download the zip for your runner from [Releases](../../releases):
   - **larp-more-better**: `Clerk-Shop-0.6.1-larp-more-better.zip`
   - **VODKA and others**: `Clerk-Shop-0.6.1.zip`
3. Extract it into the runner's main folder. The files should land here (for larp-more-better, inside its `bin` folder):
   - `plugins/clerk_shop.asi`
   - `plugins/clerk_shop_racks.txt`
   - `scripts/clerk_shop.luau`
4. Start the game and visit a clothing store.

Both zips hold the same mod. Only the folder is different.
## Good to know

- The game only loads a store's racks when you are near them. The first time you visit a store, the clerk's list can be short until you have walked past the racks once. After that the mod remembers them.
- To use another key than backslash, change `BACKUP_KEY` at the top of `scripts/clerk_shop.luau`.
- When you update, keep your own `clerk_shop_racks.txt` so the stores you visited stay remembered.

## Uninstall

Delete the three files listed above.

## Problems

Open an issue and attach the lines from `vise.log` that contain `clerk_shop`. Say which store you were in and whether both characters were there.

## Build it yourself

You need Visual Studio with the C++ build tools. Run `build.bat`: it builds the plugin into `build/` and runs the tests.

## Credits

- [VISE](https://github.com/letilav0/VISE) by letilav0 (MIT), which this mod runs on
- Made with the help of Claude

This is an unofficial fan-made mod. It contains no game files.

## License

MIT, see [LICENSE](LICENSE).