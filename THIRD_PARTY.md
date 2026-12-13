# Third-party code

Tajfun's own code is under the MIT licence in `LICENSE`. These parts come from elsewhere and keep their own notices:

| What | Where | Licence |
|---|---|---|
| The sp16plugins plug-in template (`plugin_base`, `canvas`, `entry`, `package.sh`, `cmake/`) | [hdslave/sp16plugins](https://github.com/hdslave/sp16plugins) | MIT, hdslave and the sp16plugins contributors (copied into `LICENSE`) |
| CLAP 1.2.9 headers | `external/clap/`, [free-audio/clap](https://github.com/free-audio/clap) | MIT, Alexandre Bique (`external/clap/LICENSE`) |
| `org.sixteen.screen` header `sixteen/screen.h` | `external/sp16plugins/`, from freesp16's plug-in SDK | MIT, technopop and the freesp16 contributors (`external/sp16plugins/MIT-freesp16-sdk.txt`) |
| `sixteen/screen-v1.h` | `external/sp16plugins/` | MIT, under the sp16plugins notice |
| The logo's script line, drawn from the Mr Dafoe font (by Sudtipos) | `src/subtitle.h`, made by `tools/make-subtitle.py` | SIL Open Font License 1.1 (only a picture of two words is carried, not the font) |

All of them are compiled into `tajfun.clap`; the release ZIP carries their notices in `PluginDocs/Tajfun-docs/LICENSES.txt`.

No code, samples or graphics of the Dreadbox Typhon or of Sinevibes are used: the DSP, the effects and the page are
written from scratch after the published manuals and the sound of the instrument.
