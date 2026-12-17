# Destruction-animation pages (repaged in build 279)

This hash-guarded builder reproduces the complete 279 script.img from the
**original Build277** container. It writes a new folder; copy/install is a
separate decision. It needs Python 3.11+ and `fourfury==0.13.3` from the main
requirements file. Run from the Source root:

```sh
python assets/cutscene-pages/build.py --resources-from /path/to/277/release/update/common/data/cdimages/script.img --out ../build/cutscene-pages
```

Use the matching279 image with the normal script builder. This asset builder
rejects279 as its input because that image is already repacked. Proprietary
animation assets and engine code are supplied by the release/game, not embedded
here. Input/output identities and relocation evidence are in REPRODUCIBILITY.json.

The reviewed algorithm moves five raw arrays in destr1 and two arrays plus a
24-byte record in destr2 into verified0xCD padding. It redirects only their
owning pointers. Animation names, types, timing, frames and raw data are exact.
The 78 unsupported native composite channels retain their full original final
2 MiB region, byte for byte. No quality conversion is performed. Two IMG rows
redirect to appended WADs; all 4,294 other members and previous allocations stay.

Smaller pages reduce the largest individual request in separate-page mode.
They do not reduce total virtual bytes or the combined-mode allocation size.
Only these two virtual resources exceeded2 MiB in the active resource census.
Three physical texture resources with indivisible 16–21.33 MiB chains retain the
existing physical allocator path. The rolled-back global allocator 278 is absent.

The owner reports consistent Demolition Man success after installing 279;
Trojan Voodoo has the same preventative treatment without a separately named
play test. Local structural, repeat-build and captured native-map checks passed.
These scopes are distinct; no engine code is included in this source export.
