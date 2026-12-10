# Asset repo

The generated art (lighting maps, HD areas, creatures, effects, portraits) is too big for this repo. It lives in
`E:\pst-ee-forever-assets` (GitHub: `b5635/pst-ee-forever-assets`) as plain files, and a GitHub Action there zips
them back into the five Nexus downloads on every push. Its README has the details.

## After generating assets

When `tools/hires/*`, `farm.py` or the lighting tools make new files, and you built the zips with
`pack_release.bat` / `pack_release.py`, send them over too:

```powershell
tools\sync_assets.ps1 -Version v0.1.13          # import the zips of build\package\v0.1.13, then push
tools\sync_assets.ps1 -Version v0.1.13 -NoPush  # import only, push later with E:\pst-ee-forever-assets\push_batches.bat
```

It runs `import_zip.py` for each asset zip (the plain mod zip is skipped), which rewrites only changed files and
deletes files the new zip no longer has. Then `push_batches.py` commits and pushes in batches under GitHub's 2 GB
push limit. The last push builds the release with the five zips (zips over 2 GiB come as `.001`/`.002` parts).

A missing asset repo only prints a warning. Hand import: `python -I E:\pst-ee-forever-assets\tools\import_zip.py ZIP`.

Rules: the asset repo has `core.autocrlf=false` and `.gitattributes` with `-text`; never commit there with a
different setup. No file over 100 MB.
