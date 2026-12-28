import json, pathlib

root = pathlib.Path(__file__).resolve().parent.parent
out = root / "app" / "assets" / "default_addons.json"
addons = []
for url, name in [
    ("https://v3-cinemeta.strem.io/manifest.json", "cinemeta"),
    ("https://torrentio.strem.fun/manifest.json", "torrentio"),
]:
    m = json.loads((root / "research" / f"{name}_manifest.json").read_text(encoding="utf-8"))
    addons.append({
        "transportName": "http",
        "transportUrl": url,
        "manifest": m,
        "flags": {},
    })
out.write_text(json.dumps(addons, ensure_ascii=False), encoding="utf-8")
print("wrote", out, len(addons), "addons;", out.stat().st_size, "bytes")
