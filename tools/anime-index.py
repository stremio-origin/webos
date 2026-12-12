"""Build the local Kitsu search index from anime-offline-database-minified.json on stdin."""
import json
import re
import sys
from urllib.parse import urlsplit

def normalize(title):
    return " ".join(re.sub(r"[^a-z0-9\x80-\U0010ffff]", " ", title.lower().replace("'", "")).split())

db = json.load(sys.stdin)
print("# Derived from https://github.com/manami-project/anime-offline-database", db["lastUpdate"])
print("#", db["license"]["name"], db["license"]["url"])
seen = set()
for item in db["data"]:
    kid = next((s.split("/")[-1] for s in item["sources"] if s.startswith("https://kitsu.app/anime/")), "")
    if not kid.isdigit() or kid in seen:
        continue
    seen.add(kid)
    title = " ".join(item["title"].split())
    picture = urlsplit(item["picture"])
    if picture.hostname == "cdn.myanimelist.net":
        poster = "m" + picture.path
    elif picture.hostname == "media.kitsu.app":
        poster = "k" + picture.path
    else:
        poster = f"k/anime/poster_images/{kid}/medium.jpg"
    keys = dict.fromkeys(normalize(x) for x in [title] + item["synonyms"])
    aliases = "|".join(x for x in keys if x and len(x) < 180)
    year = item["animeSeason"].get("year") or 0
    score = round(item.get("score", {}).get("median", 0) * 10)
    rank = score + min(12, len(item["relatedAnime"]) // 6) + min(10, len(item["sources"]))
    print(kid, "m" if item["type"] == "MOVIE" else "s", year, rank, poster, title, aliases, sep="\t")
