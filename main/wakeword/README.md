# Built-in wake word "Schlaumeier"

`schlaumeier.tflite` is a [microWakeWord](https://github.com/OHF-Voice/micro-wake-word) model, `schlaumeier.json` holds its
name and threshold. It was trained only with data that may be passed on, also commercially:

| Data | License |
|---|---|
| Spoken examples made with the [Piper voices](https://huggingface.co/rhasspy/piper-voices) `mls`, `thorsten` and `thorsten_emotional` | CC BY 4.0 (mls), CC0 (Thorsten Müller) |
| More speakers: the Piper voices `libritts` (high), `vctk` and `aru` (English), `mls` (French, Dutch) | CC BY 4.0 |
| Spoken examples made with the Piper voices `ramona` and `eva_k` | [M-AILABS Speech Dataset](https://github.com/i-celeste-aurora/m-ailabs-dataset) license (free use, commercial too) |
| [Multilingual LibriSpeech](https://www.openslr.org/94/), German (Pratap et al.) | CC BY 4.0 |
| [VoxPopuli](https://github.com/facebookresearch/voxpopuli), German and English (European Parliament) | CC0 |
| [DEMAND](https://zenodo.org/records/1227121) noises (Thiemann, Ito, Vincent) | CC BY 4.0 |
| [FSD50K](https://zenodo.org/records/4060432) sounds (Fonseca et al.), only the clips under CC0 | CC0 |

The room echoes were computed, and so were the children's voices: from the adult ones, with
[WORLD](https://github.com/mmorise/World). Retrain it, or train your own word, with the
[notebook](../../wakeword/Schlaumeier_WakeWord_Training.ipynb). The notebook also uses data for private use only.
