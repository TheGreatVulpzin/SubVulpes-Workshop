# SubVulpes Workshop

The Workshop holds plugins, mods and bundles for [SubVulpes](https://github.com/TheGreatVulpzin/SubVulpes) servers.
The launcher of SubVulpes will read the catalog of this repository. The launcher part is not ready yet.

## Status

The build, the index and the signature work. Plugins and mods are accepted.
The plan is in the main repository: `docs/plugin-store.md`.

## Layout

| Folder | Content |
| --- | --- |
| `official/` | Work of the SubVulpes maintainers. |
| `community/` | Work of everyone else. A maintainer approves each pull request. |
| `tools/` | The build scripts, the public key of the index and a helper for the build tools. |
| `tests/` | Tests of the build scripts. |
| `templates/` | A start for a mod, and the picture templates. |

Each content folder has three folders: `plugins/` (changes the server), `mods/` (changes the client) and `bundles/` (a plugin and a mod together).
Plugins and mods are in use. `bundles/` stays empty and reserved. The seal (Official or Community) comes from the top folder.

## How the build works

The Action in `.github/workflows/build.yml` runs on each pull request and on each push to `main`.

1. It tests the build script and refuses a committed binary file.
2. It downloads the server and the SDK from the latest releases of SubVulpes.
3. It runs `build.ps1` in each plugin folder that has one. That script writes the library of the plugin.
4. `tools/build_index.py` checks each folder and writes `index.json`.
   A plugin becomes `packages/<id>-<version>-native.svplugin`. The server program checks each manifest first.
   A mod goes through `tools/build_mod.ps1`, which writes `packages/<id>-<version>.svmod`: a fixed table of
   names, sizes and hashes, with no zip parser (see `docs/svmod.md` in SubVulpes).
5. On a push to `main`, the Action signs `index.json` with the secret key and writes `index.json.sig`.
6. It replaces the branch `dist` with the result. A pull request publishes nothing.

The launcher reads `dist`. It checks the signature with `tools/index-public.pem` (RSA, SHA-256).

```
dist/
  index.json  index.json.sig
  packages/   icons/   thumbs/   images/
```

To run the build on your computer:

```
python -I tests/test_build_index.py
python -I tools/build_index.py --out dist --server-exe path\to\subvulpes_server.exe
```

## Mods

A mod is a folder under `official/mods/<id>` or `community/mods/<id>`. It holds `mod.ini` and the data
files in the slots of the game: `texture/`, `data/texture/`, `sound/`, `model/`, `data/city.sbc`,
`data/building/` and `data/block/`. The folder name must be the `id`.

`mod.ini` needs `id`, `name`, `version`, `min_api` and `license`. These keys go to the page and the index:

| Key | Meaning |
| --- | --- |
| `required=1` | The default mark of the mod: a player must have it. |
| `requires=<id>@<version>, ...` | The mods that this mod needs. |
| `author`, `description`, `tags`, `channel`, `homepage` | The page of the item. |
| `icon.png`, `screenshots/`, `README.md`, `changelog.txt`, `breaking.txt` | The page only; none of them goes into the package. |

The index entry of a mod has `kind: "mod"`, `min_api` (the OverRosa API number), `requires`, `map`
(true when the mod has map files), and a `package` of `packages/<id>-<version>.svmod`.

A mod holds data only. The checks refuse a script, an executable, a library, a nested archive and a link.
The server owner installs the mod in `overrosa/mods`. With OverRosa compatibility on, the launcher lists
it in **Plugins & Mods**, and its switch moves the folder to `overrosa/disabled` and back.

## Add content

Read [CONTRIBUTING.md](CONTRIBUTING.md). A mod starts from [templates/mod](templates/mod).

## License

The code in this repository uses GPL-3.0. Each item in `community/` names its own license in its manifest.
