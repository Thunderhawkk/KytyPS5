"""Prepare and verify a bounded decoder input from the offline catalog."""
import argparse,csv,hashlib,json,mmap,struct,os
from collections import Counter
from pathlib import Path
from discover import Hash,decode_footer,decode_header,TYPES,atomic_json

def pack(catalog,output,hashfn):
    c=json.loads(catalog.read_text(encoding="utf-8"))
    root=Path(c["game"]).resolve()
    by_file={}
    for p in c["programs"]:
        e=next((c["occurrences"][i] for i in p["occurrences"] if c["occurrences"][i]["header"]),c["occurrences"][p["occurrences"][0]])
        by_file.setdefault(e["file"],[]).append((p,e))
    tmp=output.with_suffix(".tmp")
    with tmp.open("wb") as out:
        out.write(b"KYOFFDEC"+struct.pack("<I",len(c["programs"])))
        for name,entries in sorted(by_file.items()):
            path=(root/name).resolve()
            if not path.is_relative_to(root):raise ValueError("file outside game root")
            with path.open("rb") as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as b:
                for p,e in entries:
                    d=decode_footer(b,e["footer_offset"])
                    if not d or any(d[k]!=e[k] for k in d):raise ValueError("footer changed")
                    code=b[d["offset"]:d["offset"]+d["program_bytes"]]
                    h,_=decode_header(b,d["footer_offset"]+48,d["binary_bytes"])
                    if h!=e["header"]:raise ValueError("header changed")
                    if hashlib.sha256(code).hexdigest()!=p["sha256"] or hashfn.hex(code)!=p["xxh3"]:raise ValueError("code changed")
                    typ=TYPES.index(h["shader_type"]) if h else 0xffffffff
                    out.write(struct.pack("<QIII",int(p["xxh3"],16),typ,len(code),d["code_bytes"]))
                    out.write(code)
    os.replace(tmp,output)
    print("Prepared",len(c["programs"]),"distinct programs",output.stat().st_size,"bytes",flush=True)

def summarize(catalog,report,output):
    c=json.loads(catalog.read_text(encoding="utf-8"))
    by_hash={p["xxh3"]:p for p in c["programs"]}
    if len(by_hash)!=len(c["programs"]):raise ValueError("XXH3 collision")
    rows=list(csv.DictReader(report.open(encoding="utf-8")))
    if len(rows)!=len(by_hash) or {r["xxh3"] for r in rows}!=set(by_hash):raise ValueError("incomplete or duplicate decode report")
    counts=Counter();new=Counter();types=Counter()
    for r in rows:
        p=by_hash[r["xxh3"]];status=r["status"]
        counts[status]+=1
        if not p["known_journal_code"]:new[status]+=1
        if status=="decoded" and int(r["calls"])==0 and p["headers"] and not p["known_journal_code"]:
            for typ in p["types"]:types[typ]+=1
    result=dict(programs=len(rows),statuses=counts,new_program_statuses=new,
        new_decoded_no_calls_with_header_by_type=types,
        note="Decoder success is not successful IR translation or Vulkan compilation. Front halves, calls and runtime specializations still require exact inputs.")
    atomic_json(output,result)
    print(json.dumps(result,indent=2))
if __name__=="__main__":
    p=argparse.ArgumentParser();sub=p.add_subparsers(dest="mode",required=True)
    a=sub.add_parser("pack");a.add_argument("--catalog",type=Path,required=True);a.add_argument("--output",type=Path,required=True);a.add_argument("--hash-lib",type=Path,required=True)
    a=sub.add_parser("summary");a.add_argument("--catalog",type=Path,required=True);a.add_argument("--report",type=Path,required=True);a.add_argument("--output",type=Path,required=True)
    a=p.parse_args()
    if a.mode=="pack":pack(a.catalog,a.output,Hash(a.hash_lib))
    else:summarize(a.catalog,a.report,a.output)
