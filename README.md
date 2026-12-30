# AI Metadata, a nomacs plugin

A panel for the [nomacs](https://nomacs.org) image viewer that shows how an AI-generated image was made:
model, LoRAs and their weights, prompt, negative prompt, seed, steps, sampler, CFG… It follows the
image being displayed.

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

## Build and install

Needs CMake, a C++20 compiler, Qt 6 (base) and zlib. `scripts/build.sh` clones the nomacs sources for their
headers, at the revision of the installed Arch package; on other systems, pass it:
`scripts/build.sh https://github.com/nomacs/nomacs.git REVISION`.

```bash
scripts/build.sh
sudo install -m 755 build/libaiMetadataPlugin.so /usr/lib/nomacs-plugins/
```

To try it without installing: `QT_PLUGIN_PATH="$PWD/build" nomacs image.png`.

Build it again if it stops loading after a nomacs or Qt update.

## Use

**Plugins > AI Metadata** shows or hides the panel. It lies over the image, above nomacs' own "File Info", in the
same style. Long prompts are cut to a few lines; "Show all" unfolds them. The buttons at the top copy
everything, show the metadata as stored in the file, move the panel to the side of the window (and back;
the choice is remembered) and close it. "Hide All Panels" applies to it too.

A shortcut can be assigned in the nomacs settings once the Plugins menu has been opened. nomacs only loads plugins on
demand, so the panel has to be opened once per session. The interface is in English or French.

## Development

- `src/metadata`: reading and interpretation, without any dependency on nomacs.
- `src/plugin`: the panel.
- `build/aimeta-dump [--summary] FILE|FOLDER…` prints what the panel would show.

Licence: GPL-3.0-or-later, like nomacs.
