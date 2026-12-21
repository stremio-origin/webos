# Anime autocomplete

Some anime catalogs return an empty list until the last letter of a title.
For profiles with the Kitsu search catalog enabled, the app can match prefixes and
aliases locally while the live catalogs answer. Suggestions start at three bytes.
The index contains metadata only. Opening a card still uses the installed add-on.
Visible cards can load poster images from MyAnimeList or Kitsu.

## Build the optional index

Run these commands from the repository root before packaging. They require
Python 3, curl and zstd. The example uses the July 4, 2026 snapshot.

```bash
set -eo pipefail
mkdir -p build
curl -fLsS https://github.com/manami-project/anime-offline-database/releases/download/2026-27/anime-offline-database-minified.json.zst -o build/anime.json.zst
echo "5672cef0fd729a7f7810fc9cf7d54007612aee83fbcf44dd370359c82db6373a  build/anime.json.zst" | shasum -a 256 -c -
zstd -dc build/anime.json.zst | python3 tools/anime-index.py > build/anime.tsv
mv build/anime.tsv assets/anime.tsv
```

Run `tests/search/run.sh` to test the full index. Without the generated file
the tests use a small fixture and the app uses live searches only.
`tools/package.sh` includes the file when present. There is no runtime download
or refresh. To refresh it, regenerate from a verified release and rebuild.

The generated database derives from
[Anime Offline Database](https://github.com/manami-project/anime-offline-database)
under [ODbL 1.0 and DbCL 1.0](https://github.com/manami-project/anime-offline-database/blob/2026-27/LICENSE).
It keeps Kitsu-linked records, normalizes names and aliases, and adds a ranking score.
Retain the attribution and license in the file when redistributing it.
