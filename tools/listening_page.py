#!/usr/bin/env python3
"""Makes a page on which a person hears and rates the tracks of one agent (F9).

    python3 tools/listening_page.py quality/results-16/<name> prompts-modules.tsv

It writes listen.html into the result folder. Open the file in a browser. The page plays the files of wav/ with about
the same loudness. It keeps the ratings in the browser, and one button saves them as a TSV file. It sends nothing."""
import array
import csv
import html
import json
import math
import pathlib
import struct
import sys

TEMPLATE = """<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Listen: @NAME@</title><style>
body{font:15px/1.45 -apple-system,sans-serif;margin:0 auto;max-width:900px;padding:24px;color:#1d1d1f;background:#fff}
h1{font-size:22px}p{margin:6px 0}.track{border-top:1px solid #ddd;padding:12px 0}.track.on{background:#f3f7ff}
.facts{color:#666;font-size:13px}audio{width:100%;height:34px;margin:6px 0}button{font:inherit;padding:3px 10px;
margin-right:4px;border:1px solid #bbb;border-radius:6px;background:#fff;color:inherit;cursor:pointer}
button.set{background:#1a5fd0;color:#fff;border-color:#1a5fd0}input{font:inherit;padding:3px 8px;width:min(360px,60%);
border:1px solid #bbb;border-radius:6px;background:#fff;color:inherit}
@media(prefers-color-scheme:dark){body,button,input{background:#17181a;color:#eee}.track{border-color:#333}
.track.on{background:#1c2638}.facts{color:#aaa}}
</style></head><body><h1>@NAME@</h1>
<p>1 = bad, 5 = you want to use it in a song. The keys 1 to 5 rate the track that plays. Space stops it. N plays the
next one.</p><p><button id="save">Save the ratings as TSV</button> <span id="count"></span></p>@TRACKS@
<script>
const key='listen:@NAME@',data=JSON.parse(localStorage.getItem(key)||'{}'),tracks=[...document.querySelectorAll('.track')];
let current=null;
const of=t=>data[t.dataset.number]||(data[t.dataset.number]={});
function show(){for(const t of tracks)for(const b of t.querySelectorAll('button'))
b.classList.toggle('set',of(t).score==b.textContent);localStorage.setItem(key,JSON.stringify(data));
document.getElementById('count').textContent=tracks.filter(t=>of(t).score).length+' of '+tracks.length+' rated'}
for(const t of tracks){const a=t.querySelector('audio');a.volume=+t.dataset.volume;
a.onplay=()=>{for(const o of tracks)if(o!==t)o.querySelector('audio').pause();tracks.forEach(o=>o.classList.toggle('on',o===t));current=t};
for(const b of t.querySelectorAll('button'))b.onclick=()=>{of(t).score=+b.textContent;show()};
const i=t.querySelector('input');i.value=of(t).comment||'';i.oninput=()=>{of(t).comment=i.value;show()}}
document.onkeydown=e=>{if(e.target.tagName==='INPUT'||e.metaKey||e.ctrlKey||e.altKey)return;
if(current&&e.key>='1'&&e.key<='5'){of(current).score=+e.key;show()}
const a=current&&current.querySelector('audio');if(e.key===' '&&a){e.preventDefault();a.paused?a.play():a.pause()}
if(e.key==='n'){const t=tracks[(tracks.indexOf(current)+1)%tracks.length];t.scrollIntoView({block:'center'});t.querySelector('audio').play()}};
document.getElementById('save').onclick=()=>{const clean=s=>(s||'').replace(/[\\t\\n]/g,' ');
const text='number\\tscore\\tcomment\\n'+tracks.map(t=>[t.dataset.number,of(t).score||'',clean(of(t).comment)].join('\\t')).join('\\n')+'\\n';
const link=document.createElement('a');link.href=URL.createObjectURL(new Blob([text]));link.download='ratings.tsv';link.click()};
show();</script></body></html>"""


def loudness(path):
    """The level of a file from octet_render (WAV with 32-bit floats) as RMS, or None for a different format."""
    data = path.read_bytes()
    position, is_float = 12, False
    while position + 8 <= len(data):
        name, size = struct.unpack_from("<4sI", data, position)
        position += 8
        if name == b"fmt ":
            kind, _, _, _, _, bits = struct.unpack_from("<HHIIHH", data, position)
            if kind == 0xFFFE:  # the extended format has the real kind at a later place
                kind = struct.unpack_from("<H", data, position + 24)[0]
            is_float = kind == 3 and bits == 32
        elif name == b"data":
            if not is_float:
                return None
            samples = array.array("f", data[position:position + min(size, len(data) - position) // 4 * 4])[::7]
            return math.sqrt(sum(s * s for s in samples) / max(len(samples), 1))
        position += size + size % 2
    return None


def main():
    folder = pathlib.Path(sys.argv[1])
    prompts = pathlib.Path(__file__).parent.parent / "quality" / (sys.argv[2] if len(sys.argv) > 2 else "prompts.tsv")
    modules = {}
    if (folder / "modules.tsv").exists():
        modules = {row["number"]: row for row in csv.DictReader((folder / "modules.tsv").open(), delimiter="\t")}
    rows = [row for row in csv.DictReader(prompts.open(), delimiter="\t")
            if (folder / "wav" / f"{row['number']}.wav").exists()]
    levels = {row["number"]: loudness(folder / "wav" / f"{row['number']}.wav") for row in rows}
    known = sorted(level for level in levels.values() if level)
    target = known[len(known) // 4] if known else 1  # the browser can only make a file quieter
    tracks = []
    for row in rows:
        number, level = row["number"], levels[row["number"]]
        used = modules.get(number, {})
        names = " ".join(x for x in (used.get("voice", "-"), used.get("fx", "-")) if x != "-") or "no modules"
        title = next((json.loads(file.read_text()).get("title", "") for file in
                      (folder / "repair" / f"{number}.json", folder / "first" / f"{number}.json") if file.exists()), "")
        volume = min(1.0, target / level) if level else 1.0
        tracks.append(f'<div class="track" data-number="{number}" data-volume="{volume:.3f}">'
                      f'<b>{number}</b> {html.escape(row["prompt"])}'
                      f'<p class="facts">{html.escape(title)}. {html.escape(names)}</p>'
                      f'<audio controls loop preload="none" src="wav/{number}.wav"></audio>'
                      + "".join(f"<button>{score}</button>" for score in range(1, 6))
                      + '<input placeholder="Comment, for example: too bright"></div>')
    page = TEMPLATE.replace("@TRACKS@", "\n".join(tracks)).replace("@NAME@", html.escape(folder.resolve().name))
    (folder / "listen.html").write_text(page)
    print(folder / "listen.html")


if __name__ == "__main__":
    main()
