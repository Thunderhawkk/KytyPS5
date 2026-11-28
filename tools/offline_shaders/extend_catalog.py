"""Extend a verified local shader catalog without rescanning unchanged files."""
import argparse,copy,hashlib,json,os,sys,time
from collections import Counter
from pathlib import Path
from discover import Hash,select_files,scan_file,journal_blocks,atomic_json,sha

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--base",type=Path,required=True)
    ap.add_argument("--output",type=Path,required=True)
    ap.add_argument("--hash-lib",type=Path,required=True)
    args=ap.parse_args()
    start=time.monotonic()
    base_path=args.base.resolve();out=args.output.resolve()
    if out==base_path.parent or (out/"catalog.json").exists():raise ValueError("use a new output directory")
    out.mkdir(parents=True,exist_ok=True)
    base_digest=sha(base_path.read_bytes())
    base=json.loads(base_path.read_text(encoding="utf-8"))
    root=Path(base["game"]).resolve();journal=Path(base["journal"]).resolve()
    journal_digest=sha(journal.read_bytes())
    hashfn=Hash(args.hash_lib)
    known,counts=journal_blocks(journal,hashfn)
    if any(counts[x] for x in ("torn","bad_checksum","invalid_stage")):raise ValueError("invalid journal")
    files=base["files"];oldfiles={f["file"]:f for f in files}
    candidates=select_files(root,True)
    by_name={p.relative_to(root).as_posix():p for p in candidates}
    for name,f in oldfiles.items():
        p=by_name.get(name)
        if p is None or p.stat().st_size!=f["bytes"] or p.stat().st_mtime_ns!=f["mtime_ns"]:raise ValueError("previously scanned source changed: "+name)
    remain=[p for p in candidates if p.relative_to(root).as_posix() not in oldfiles]
    programs={p["sha256"]:p for p in base["programs"]}
    prior=set(programs);old_headers={h for p in programs.values() for h in p["headers"]}
    for p in programs.values():
        p["types"]=set(p["types"]);p["headers"]=set(p["headers"])
    occ=base["occurrences"];old_occ=len(occ);delta=[];allbytes=sum(p.stat().st_size for p in remain);done=0
    print("Remaining",len(remain),"files",allbytes,"bytes",flush=True)
    for i,path in enumerate(remain,1):
        before=path.stat()
        old_len=len(programs);first=len(occ)
        stats=scan_file(path,root,hashfn,programs,occ)
        after=path.stat()
        if (before.st_size,before.st_mtime_ns)!=(after.st_size,after.st_mtime_ns):raise ValueError("source changed during scan")
        entry=dict(file=path.relative_to(root).as_posix(),bytes=before.st_size,mtime_ns=before.st_mtime_ns,counts=dict(stats))
        files.append(entry);done+=before.st_size
        detail=dict(**entry,new_unique_programs=len(programs)-old_len,occurrences=len(occ)-first)
        delta.append(detail)
        print(f"[{i}/{len(remain)}] {done/2**30:.2f}/{allbytes/2**30:.2f} GiB {entry['file']} occurrences={detail['occurrences']} new={detail['new_unique_programs']}",flush=True)
        atomic_json(out/"progress.json",dict(status="scanning",files_done=i,files_total=len(remain),bytes_done=done,bytes_total=allbytes,new_unique=len(programs)-len(prior),new_occurrences=len(occ)-old_occ))
    for name,p in by_name.items():
        f=next(x for x in files if x["file"]==name)
        if p.stat().st_size!=f["bytes"] or p.stat().st_mtime_ns!=f["mtime_ns"]:raise ValueError("source changed: "+name)
    if sha(journal.read_bytes())!=journal_digest or sha(base_path.read_bytes())!=base_digest:raise ValueError("journal or base changed during scan")
    types=Counter();newtypes=Counter();all_headers=set()
    for p in programs.values():
        p["known_journal_code"]=p["sha256"] in known.get(p["xxh3"],set())
        p["types"]=sorted(p["types"]);p["headers"]=sorted(p["headers"])
        all_headers.update(p["headers"])
        types.update(p["types"])
        if p["sha256"] not in prior:newtypes.update(p["types"])
    new=[p for k,p in programs.items() if k not in prior]
    dup=sum(o["program_sha256"] in prior for o in occ[old_occ:])
    newocc=len(occ)-old_occ
    summary=dict(scanned_files=len(files),scanned_bytes=sum(f["bytes"] for f in files),occurrences=len(occ),unique_programs=len(programs),
        unique_validated_header_programs=sum(bool(p["headers"]) for p in programs.values()),validated_header_occurrences=sum(o["header"] is not None for o in occ),
        journal_unique_code_hashes=len(known),journal_matching_hashes=len({p["xxh3"] for p in programs.values() if p["known_journal_code"]}),
        known_unique_programs=sum(p["known_journal_code"] for p in programs.values()),new_unique_programs=sum(not p["known_journal_code"] for p in programs.values()),
        new_unique_programs_with_header=sum(not p["known_journal_code"] and bool(p["headers"]) for p in programs.values()),shader_type_counts=dict(types),journal_frames=dict(counts),
        additional_files=len(remain),additional_bytes=allbytes,additional_occurrences=newocc,additional_occurrences_matching_prior_code=dup,
        additional_unique_programs=len(new),additional_unique_with_header=sum(bool(p["headers"]) for p in new),
        additional_unique_without_header=sum(not p["headers"] for p in new),additional_type_counts=dict(newtypes),
        additional_distinct_header_digests=len(all_headers-old_headers),prior_unique_programs=len(prior),
        elapsed_seconds=round(time.monotonic()-start,2))
    base.update(scope="all non-hidden files outside emulator and dev directories; unchanged prior files retained",journal_sha256=journal_digest,
        programs=list(programs.values()),occurrences=occ,files=files,summary=summary,base_catalog_sha256=base_digest)
    atomic_json(out/"catalog.json",base)
    atomic_json(out/"summary.json",summary)
    atomic_json(out/"additional-files.json",delta)
    atomic_json(out/"new-programs.json",new)
    atomic_json(out/"progress.json",dict(status="complete",**summary))
    print(json.dumps(summary,indent=2),flush=True)
if __name__=="__main__":main()
