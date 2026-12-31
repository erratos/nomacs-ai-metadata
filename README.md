# AI Metadata, a nomacs plugin

A panel for the [nomacs](https://nomacs.org) image viewer that shows how an AI-generated image was made:
model, LoRAs and their weights, prompt, negative prompt, seed, steps, sampler, CFG… It follows the
image being displayed.

![The panel on a ComfyUI image, in French: model, LoRA, start of the prompt, settings](docs/panel.png)

## Supported sources

| Source | Read from | Tested on |
|---|---|---|
| ComfyUI | the executed graph (`prompt`) | thousands of real images |
| AUTOMATIC1111, Forge, Civitai | `parameters`, EXIF `UserComment` | hundreds of real images |
| Draw Things, SwarmUI, Tensor.Art | XMP, `parameters`, `generation_data` | some real images |
| InvokeAI, Fooocus | `invokeai_metadata`, EXIF `UserComment` | one real image each, synthetic data |
| NovelAI, Midjourney | PNG text | synthetic data only |
| Easy Diffusion, old InvokeAI (`sd-metadata`) | PNG text | not tested |
| OpenAI, Google, Firefly… | Content Credentials (C2PA) | names the service; these files hold no prompt |

Containers: PNG, JPEG, WebP, and EXIF in AVIF, HEIF, JPEG XL and TIFF. Only PNG and JPEG were tested on real files.

### ComfyUI

ComfyUI does not store "the prompt" or "the model", but the whole graph of nodes. The plugin starts from
the node that saved the file (recognised by its file name prefix), walks back to the sampler, then to
the prompts, model and LoRAs, through switches, text concatenations and replacements. Other samplers
(upscale, face fix) are listed as other passes. Unknown custom nodes are handled by the names of their inputs.

Some values are not in the file, and the panel says so:

- a prompt written by a language model during the run, or read from a text file;
- which line of a list of prompts was used;
- values computed by a math node, shown as "(computed)".

Images whose metadata was removed (most social networks, some download sites) show nothing.

## Build and install on Linux

Needs nomacs 3.21 or later, built with Qt 6 and plugin support; git, CMake and a C++20 compiler; the development
files of Qt 6 (base), zlib and Exiv2.

| Distribution | Packages, besides nomacs |
|---|---|
| Arch | `git cmake gcc make qt6-base zlib exiv2` |
| Fedora | `git cmake gcc-c++ make qt6-qtbase-devel zlib-devel exiv2-devel` |
| openSUSE | `git cmake gcc-c++ make qt6-base-devel zlib-devel libexiv2-devel` |

```bash
scripts/build.sh
scripts/install.sh
```

`build.sh` asks the installed nomacs for its version, and takes the matching headers from the nomacs repository:
releases and development versions (such as `nomacs-git`) both work. If it guesses wrong, give it a tag or a commit:
`scripts/build.sh 3.23.5`. For a nomacs that is not in `PATH`, set `NOMACS` to its full path for both scripts; for a
fork, set `NOMACS_REPO` to the address of its repository.

**Run both scripts again after each update of nomacs or Qt.**

Tested with nomacs 3.21.0, 3.22.4 (Fedora 45), 3.23.3 (openSUSE Tumbleweed), 3.23.5 and a development version (Arch).
The nomacs package of Debian 13 is built without plugin support: no plugin can work there, and `build.sh` says so.
Flatpak and macOS are not supported.

`install.sh` needs no root access (`--remove` undoes it). It copies the plugin to `~/.local/share/nomacs-ai-metadata` and
a small launcher to `~/.local/bin/nomacs`, which must come before the folder of nomacs in `PATH`. nomacs only loads its
plugins when its Plugins menu opens; the launcher makes it do so at startup, so that the panel is always in the
Panels menu. Without the launcher, copying `build/libaiMetadataPlugin.so` to `/usr/lib/nomacs-plugins/` works too, but the
Plugins menu has to be opened once per session.

To try it without installing: `QT_PLUGIN_PATH="$PWD/build" QT_QPA_GENERIC_PLUGINS=nomacs-ai-metadata nomacs image.png`.

## Windows (experimental)

The workflow in `.github/workflows/windows.yml` builds the plugin for the official Windows version of nomacs, and
starts nomacs with it. Take the zip made for **your exact version of nomacs** from the
[releases](https://github.com/erratos/nomacs-ai-metadata/releases), then:

1. Close nomacs, and copy the `plugins` and `generic` folders into the folder of `nomacs.exe`.
2. So that the panel is available from the start, run this once in a terminal, then sign out and back in:
   `setx QT_QPA_GENERIC_PLUGINS nomacs-ai-metadata`. Only nomacs reacts to it. Without it, the Plugins menu has to be opened
   once per session.

To remove it, delete `plugins\aiMetadataPlugin.dll` and `generic\aiMetadataStarter.dll`, and run
`reg delete HKCU\Environment /v QT_QPA_GENERIC_PLUGINS`.

To build it yourself, with Visual Studio and a Qt that is not newer than the one of nomacs, follow the steps of the workflow. CMake
makes the missing import library from `nomacsCore.dll`.

## Use

**Panels > AI Metadata**, in the menu bar or the context menu, shows or hides the panel. Like the native panels,
it comes back at the next start if it was open. It lies over the image, above nomacs' own "File Info", in the
same style. Long prompts are cut to a few lines; "Show all" unfolds them. The buttons at the top copy
everything, show the metadata as stored in the file, move the panel to the side of the window (and back;
the choice is remembered) and close it. "Hide All Panels" applies to it too.

A shortcut can be assigned to the entry of the Plugins menu in the nomacs settings. The interface is in English or French.

## Development

- `src/metadata`: reading and interpretation, without any dependency on nomacs.
- `src/plugin`: the panel.
- `src/starter`: makes nomacs load its plugins at startup.
- `tests/make-sample.py FILE` writes an image with made-up settings, to try the panel.
- `build/aimeta-dump [--summary] FILE|FOLDER…` prints what the panel would show.

Licence: GPL-3.0-or-later, like nomacs.
