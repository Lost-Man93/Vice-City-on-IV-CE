# Configuration

`game/` holds the text files release build 2026.12.16 ships (64 bit; the 32-bit package has the same files minus the renderer's), at the paths they have in the game folder.

- `manifest.json`: identity of the model, vehicle, ped, handling and radio files, and the IDE load order.
- `runtime-defaults.json`: identity of the settings files. These are the public defaults, not anyone's live settings.
- `model-order.json`: the shipped model list.

## Settings

`VCCore.ini` is the only settings file of `VCCore.asi`. The old `VCMusic.ini`, `VCCutscene.ini`, `VCScriptHook.ini`,
`ProjectThunderCE.ini`, `GTAIV.XboxRainDroplets.ini` and `AudioMap.ini` belonged to plugins that are now part of it;
nothing reads them.

## Model order

Objects, peds, cars and weapons share one numbered list, in the order the IDE files are loaded. Saved games refer to models
by that number: inserting, removing or moving a definition makes old saves show the wrong model. Add new definitions after
the last one only.

`tools/check_model_order.py` compares the 5,426 shipped definitions, the file identities and, with `--root`, the game's
`GAME.DAT16`. `hier` records do not count, and an MLO counts once.

Keep `stationslimit.txt` at 10 and leave the station list in `GAME.DAT16` alone. Changing them broke existing saves twice.
