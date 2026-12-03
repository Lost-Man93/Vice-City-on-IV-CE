# Contextual litter asset recipe — Build287

The native controller/map/pins are in native/vccore and compile into VCCore.asi.
This directory rebuilds the paired WPFL from the original279 core dictionary and
four prepared DDS inputs. Both outputs are pinned to exact hashes. Requires
fourfury==0.13.3; image conversion additionally uses Pillow13.0.0. Original game
art/geometry is supplied externally, not embedded in this source snapshot.

1. Supply the four original64x64 RGBA PNGs named in source-textures.json, decoded
from Vice City2002 particle.txd. Their PNG SHA256 values must match the manifest.
2. Run `python assets/contextual-litter/upscale_originals.py --png-dir /path/to/pngs --out /new/texture-folder`.
3. Run `python assets/contextual-litter/build.py --resources-from /path/to/279/gta_core.wpfl --textures-dir /new/texture-folder --out /new/wpfl-folder`.

Alternatively supply the exact prepared DDS files identified by texture-inputs.json.
The converter uses premultiplied-alpha Lanczos64-to128 scaling and full mip chains.
The writer preserves original records and adds typed clones; the old automatic
wind_debris binding becomes a zero-event rule so the context controller chooses
where litter spawns. IV printed newspapers are excluded to retain1986 immersion.
The current compiled controller pins this WPFL and the matching287 script image.
The earlier assets/cutscene-pages builder remains a historical277-to279 recipe;
use the current287 script container with the normal96-script builder.
