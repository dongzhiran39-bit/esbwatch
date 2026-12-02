import asyncio, json, subprocess, edge_tts, os
segs=[]; cur=None
for l in open("narration.txt"):
    l=l.strip()
    if not l: continue
    if l.startswith("["): cur={"name":l[1:-1],"lines":[]}; segs.append(cur)
    else: cur["lines"].append(l)
async def go():
    for si,s in enumerate(segs):
        for li,t in enumerate(s["lines"]):
            f=f"build/{si:02d}_{li:02d}.mp3"
            if not os.path.exists(f):
                await edge_tts.Communicate(t, "en-US-AndrewNeural", rate="-4%").save(f)
asyncio.run(go())
out=[]
for si,s in enumerate(segs):
    items=[]
    for li,t in enumerate(s["lines"]):
        f=f"build/{si:02d}_{li:02d}.mp3"
        d=float(subprocess.check_output(["ffprobe","-v","error","-show_entries","format=duration","-of","csv=p=0",f]))
        items.append({"file":f,"text":t,"dur":d})
    out.append({"name":s["name"],"items":items})
json.dump(out,open("build/tts.json","w"),indent=1)
tot=sum(i["dur"] for s in out for i in s["items"])
for s in out: print(s["name"], round(sum(i["dur"] for i in s["items"]),1))
print("speech total", round(tot,1))
