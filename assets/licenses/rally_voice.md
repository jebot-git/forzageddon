# Rally co-driver voice

The pace-note clips were synthesized with Piper's `en_GB-northern_english_male-medium` voice. It was trained on the Northern English male recordings from OpenSLR 83, collected by Isin Demirsahin, Oddur Kjartansson, Alexander Gutkin and Clara Rivera (© 2018, 2019 Google, Inc.). Forzageddon authored the call text and timing, synthesized every introduction, distance, turn, and warning with one model, and trimmed, level-matched and resampled the speech to 24 kHz. The resulting `audio/pace_*.pcm` clips are distributed under CC BY-SA 4.0. [Voice model and model card](https://huggingface.co/rhasspy/piper-voices/tree/main/en/en_GB/northern_english_male/medium) · [Training corpus](https://www.openslr.org/83/) · [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/)


## Historical directions

The following sections mix adapted junction directions from the organizers' exact-year tulip road books with turn grades generated from the mapped in-game road. The road books record junction choices and particular hazards. The spoken lines paraphrase those directions, and the in-game distances use the road geometry after the stages were shortened.

| Stage | Road book directions used |
| --- | --- |
| Pantperthog 2007 Section | The directions at junctions 3–7, including the drop on the left after junction 6. [Bulldog Rally 2007 Road Book, PDF pages 37–38](https://www.wssccrally.org.uk/wsscc/uploads/file/Documents/2007RdBk.pdf#page=37) |
| Dyfi Main 1998 Section | The directions at junctions 3–6. The in-game start is at junction 2 and its finish is at junction 7. [Bulldog Rally 1998 Road Book, PDF pages 46–47](https://www.wssccrally.org.uk/wsscc/uploads/file/Documents/1998NatARoadBook.pdf#page=46) |
| Dyfi Main 2007 Section | Junction 10 turns sharply back to the right with a drop outside. Junction 11 takes the right exit at the crossroads. [Bulldog Rally 2007 Road Book, PDF page 28](https://www.wssccrally.org.uk/wsscc/uploads/file/Documents/2007RdBk.pdf#page=28) |

The separately issued subjective notes for those years were unavailable in the public organizer archives. The game uses its own numbered bend scale. OpenRally's separation of route waypoints and tulip directions, and the Richard Burns Rally manual's distinction between bend, direction and caution calls, are references. [OpenRally roadbook example](https://github.com/openrally/openrally/blob/master/cross-country/example.gpx) · [Richard Burns Rally manual](https://manualzz.com/doc/31463515/richard-burns-rally-rally-game-user-manual)

## Calls on the imported Welsh sections

The following directions match the competition route to junctions and structures on the source roads. Distances use the in-game start of each section.

| Section | Co-driver directions and source features |
| --- | --- |
| Great Orme 2011 | At 1.37 km, keep right on Marine Drive past the road climbing inland. [Great Orme stage guide, p. 61](https://www.docdroid.net/file/download/QDR8UAR/autosport-45-2011-11-10-pdf.pdf#page=61) · [OSM junction](https://www.openstreetmap.org/node/5064705259) |
| Mydroilyn 2025 | Turn left off the B4342 at 1.14 km, straight past the side road at 3.05 km, then keep right at 4.16 km. [Stage map, p. 63](https://www.carmarthenshire.gov.wales/media/yozlrfbc/order-english-2025.pdf#page=63) · [B4342 junction](https://www.openstreetmap.org/node/567575353) · [Side road](https://www.openstreetmap.org/node/1664665053) · [Fork](https://www.openstreetmap.org/node/774003924) |
| Nant y Moch 2025 | Straight past the side road at 1.48 km. The route crosses the reservoir dam from 2.30 km. [Stage map, p. 65](https://www.carmarthenshire.gov.wales/media/yozlrfbc/order-english-2025.pdf#page=65) · [Junction](https://www.openstreetmap.org/node/1191272350) · [Dam](https://www.openstreetmap.org/way/805414842) |
| Y Diafol 2025 | Keep right at 1.98 km. Cross the 17 m bridge at 3.21 km. [Stage map, p. 61](https://www.carmarthenshire.gov.wales/media/yozlrfbc/order-english-2025.pdf#page=61) · [Fork](https://www.openstreetmap.org/node/264492391) · [Bridge](https://www.openstreetmap.org/way/894176182) |

To regenerate the clips, install `piper-tts==1.9.0` in a Python environment with FFmpeg on the path. Download the ONNX model and its companion `.onnx.json` into the same directory.

```sh
python tools/bake_pace_voice.py /path/to/en_GB-northern_english_male-medium.onnx
```
