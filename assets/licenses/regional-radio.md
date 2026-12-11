# Regional radio music

HoliznaCC0 released each recording below under the [CC0 1.0 Universal dedication](https://creativecommons.org/publicdomain/zero/1.0/). Each linked track page identifies the artist and the recording’s license. The game bundles each complete recording in stereo at 48 kHz. XR64's MOP1 encoder writes 20 ms Opus packets with a 64 kb/s variable-bitrate target. The source recordings are the artist's 320 kb/s stereo MP3 downloads. Each receives a fixed gain adjustment targeting −16 LUFS integrated loudness with a −2 dBTP ceiling before encoding.

| Region | Recording | Album | Length |
| --- | --- | --- | ---: |
| Cinder Vale | [Retro Synths](https://freemusicarchive.org/music/holiznacc0/power-pop/retro-synths/) | Power Pop! | 3:43 |
| Cinder Vale | [50 Over The Speed Limit](https://freemusicarchive.org/music/holiznacc0/power-pop/50-over-the-speed-limit/) | Power Pop! | 2:11 |
| Dyfi | [Grunge](https://freemusicarchive.org/music/holiznacc0/rock-montage/grunge/) | Rock Montage | 1:49 |
| Dyfi | [Punk](https://freemusicarchive.org/music/holiznacc0/rock-montage/punk/) | Rock Montage | 2:12 |
| Great Orme | [Ocean Memory](https://freemusicarchive.org/music/holiznacc0/ocean-memory-lo-fi-chill/ocean-memory/) | OCEAN MEMORY ( Lo-fi Chill ) | 2:31 |
| Great Orme | [Cold (Salt) Water](https://freemusicarchive.org/music/holiznacc0/ocean-memory-lo-fi-chill/cold-salt-water/) | OCEAN MEMORY ( Lo-fi Chill ) | 2:33 |
| Mydroilyn | [1 (jazz)](https://freemusicarchive.org/music/holiznacc0/busted-guitar-jazz/1-jazz/) | Busted Guitar (JAZZ) | 2:03 |
| Mydroilyn | [3 (jazz)](https://freemusicarchive.org/music/holiznacc0/busted-guitar-jazz/3-jazz/) | Busted Guitar (JAZZ) | 2:42 |
| Nant y Moch | [City In The Rearview](https://freemusicarchive.org/music/holiznacc0/we-drove-all-night/city-in-the-rearview/) | We Drove All Night | 2:56 |
| Nant y Moch | [Quiet Moonlit Countrysides](https://freemusicarchive.org/music/holiznacc0/we-drove-all-night/quiet-moonlit-countrysides/) | We Drove All Night | 5:38 |
| Y Diafol | [ONLY HUMAN](https://freemusicarchive.org/music/holiznacc0/phonk-aura-farming/only-human/) | PHONK - AURA FARMING | 3:55 |
| Y Diafol | [Pantheon](https://freemusicarchive.org/music/holiznacc0/phonk-aura-farming/pantheon/) | PHONK - AURA FARMING | 3:12 |

## Rebuilding the radio assets

Download the original audio from each linked track page into one directory as `<track-slug>.source.mp3`. Use the final component of the track URL as the slug. From the project root, run `python3 tools/radio/bake.py /path/to/downloads`. The baker checks each source against its recorded SHA-256, applies the measured stereo gain, then invokes the pinned XR64 encoder. It requires Python 3.11 or newer, FFmpeg, a C++20 compiler, pkg-config, and the libopus development package. For a single track, append its slug to the command.
