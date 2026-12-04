# Publishing a new version

One command builds, tests and publishes a mod:

```
python publish.py antpocalypse 1.2 "Fire Ants now drop more XP. Fixed the Queen getting stuck on cliffs."
python publish.py tiberium-bloom 1.1 "Stock prices react faster to blooms."
```

It sets the version in `ccmod.json`, builds, runs every test, packs the zip, commits and pushes `dev`,
creates the GitHub release, uploads the mod to the Steam Workshop, adds the patch note and download
link to the website catalogue, commits and pushes the website, and opens the `dev` -> `main` pull
requests. It stops at the first problem, and a failed test stops it before anything is published.

Then:

1. Upload `includes/mods-catalogue.php` to the website by FTP.
2. Merge the two pull requests on GitHub.

The note goes on the website, the GitHub release and the Workshop change notes, so write it for players.

## Try it first

```
python publish.py tiberium-bloom 1.1 "..." --dry-run
```

builds, tests and packs, then shows the website change it would make. Nothing leaves this computer
and `ccmod.json` is put back.

## If it stops halfway

Fix the problem and run the same command again. The commit, release and patch note are not repeated.
If the Workshop upload already went through, add `--skip-workshop`.

## Maps

Maps are not uploaded by the script. If a map changed (the script says so when its generator changed
since the last release), republish it from the map editor with File > Publish.

## One-time setup

1. **GitHub CLI.** In PowerShell: `winget install GitHub.cli`, open a new terminal, then `gh auth login`
   (GitHub.com, HTTPS, log in with a browser).
2. **SteamCMD.** Download it from Valve's developer site (`steamcmd.zip`), unzip it to `C:\steamcmd`,
   and run `C:\steamcmd\steamcmd.exe +login <your Steam user name> +quit` once. Enter your password and
   Steam Guard code there. It remembers the login, so the script never needs your password.
3. **Settings.** Create `publish.local.json` next to `publish.py` (git ignores it):

   ```json
   { "steam_user": "your Steam user name" }
   ```

   Also accepted: `"steamcmd"` if it is not in `C:\steamcmd`, and `"website"` if the website folder moves.
