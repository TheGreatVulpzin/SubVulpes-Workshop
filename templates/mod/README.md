# A mod template

1. Copy this folder to `official/mods/<id>` or `community/mods/<id>`.
   The folder name must be the `id` of `mod.ini`.
2. Change `mod.ini`. The keys `id`, `name`, `version`, `min_api` and `license` are required.
   `required=1` marks the mod as required for every player; the server owner can change the mark.
3. Put the data in the slots: `texture/`, `data/texture/`, `sound/`, `model/`, `data/city.sbc`,
   `data/building/` and `data/block/`. A file outside a slot is left out of the package.
4. Add `icon.png` (square PNG from 64 to 512 pixels, at most 128 KiB) and pictures in
   `screenshots/` (PNG or JPEG, at most 8). The Workshop page shows them.
5. Run `tools/build_mod.ps1 -Folder <folder> -Out dist\packages`. It makes
   `<id>-<version>.svmod`, the package that the index names.
6. Run `python -I tests/test_build_index.py` and `python -I tools/build_index.py --out dist`.

A mod holds data only. The checks refuse a script, an executable, a library, a zip and a link.
