"""Read-only local shader catalog. Never modifies the live journal/cache."""
import argparse
from collections import Counter, defaultdict
import ctypes
import hashlib
import json
import mmap
import os
from pathlib import Path
import struct
import sys
import time

FOOTER=b"barefoot"
HEADER=b"1234\x18\0\0\0"
MAX_CODE=16<<20
MAX_META=1<<20
MAX_HEADER=1<<20
TYPES=("CS","PS","GS","HS","GSFront","HSFront","GSBack","HSBack","FS")
def u32(b,o): return struct.unpack_from("<I",b,o)[0]
def u64(b,o): return struct.unpack_from("<Q",b,o)[0]
def align16(n): return (n+15)&~15
def sha(b):return hashlib.sha256(b).hexdigest()

class Hash:
    def __init__(self,path):
        self.lib=ctypes.CDLL(str(path.resolve()))
        self.f=self.lib.offline_xxh3
        self.f.argtypes=[ctypes.c_void_p,ctypes.c_size_t]
        self.f.restype=ctypes.c_uint64
    def __call__(self,b):return self.f(b,len(b))
    def hex(self,b):return f"{self(b):016x}"

def decode_footer(b,at):
    if at<0 or at+48>len(b) or b[at:at+8]!=FOOTER:return None
    w=struct.unpack_from("<12I",b,at)
    code,literal,meta=w[5:8]
    size=align16(code)+literal
    whole=align16(size)+align16(meta)+48
    start=at+48-whole
    # Same code/literal/metadata layout as ImportHints, with bounded lengths.
    if w[4]!=1 or not code or code%4 or not size or size%4 or size>MAX_CODE or meta>MAX_META or start<0 or start%4:
        return None
    return dict(offset=start,footer_offset=at,code_bytes=code,literal_bytes=literal,
                program_bytes=size,metadata_bytes=meta,binary_bytes=whole)

def decode_header(b,off,whole):
    # Serialized Shader, AGC v24; relative pointers are relative to their field.
    if off+96>len(b) or b[off:off+8]!=HEADER:return None,"missing_agc_header"
    hsize,ssize,constant,target,inputs=struct.unpack_from("<5I",b,off+64)
    scratch,outputs,special=struct.unpack_from("<3H",b,off+84)
    typ,cx,sh=struct.unpack_from("<3B",b,off+90)
    if hsize<96 or hsize>MAX_HEADER or off+hsize>len(b) or ssize!=whole or typ>=len(TYPES):
        return None,"header_size_type_or_binary_size"
    h=b[off:off+hsize]
    def ptr(base,field,count,stride):
        p=base+field
        if p+8>len(h):raise ValueError("pointer_field")
        rel=struct.unpack_from("<q",h,p)[0]
        if not rel:
            if count:raise ValueError("null_array")
            return None
        addr=p+rel
        if addr<96 or addr>len(h) or count*stride>len(h)-addr:raise ValueError("relative_pointer_bounds")
        return addr
    try:
        # Code pointer is supplied separately to AgcCreateShader, not dereferenced.
        user=ptr(0,8,0,1)
        cp=ptr(0,24,cx,8);sp=ptr(0,32,sh,8)
        special_p=ptr(0,40,special,1)
        ip=ptr(0,48,inputs,4);op=ptr(0,56,outputs,4)
        data=None
        if user is not None:
            if user+56>len(h):raise ValueError("user_data_bounds")
            eud,srt,direct,*sharp=struct.unpack_from("<7H",h,user+40)
            dp=ptr(user,0,direct,2)
            sharp_p=[ptr(user,8+8*i,n,2) for i,n in enumerate(sharp)]
            data=dict(eud_size_dw=eud,srt_size_dw=srt,direct_count=direct,sharp_counts=sharp,
                      direct_offsets=[struct.unpack_from("<H",h,dp+i*2)[0] for i in range(direct)] if dp is not None else [],
                      sharp_offsets=[[struct.unpack_from("<H",h,a+i*2)[0] for i in range(n)] if a is not None else [] for a,n in zip(sharp_p,sharp)])
        def regs(a,n):return [list(struct.unpack_from("<II",h,a+i*8)) for i in range(n)] if a is not None else []
        def sem(a,n):return [u32(h,a+i*4) for i in range(n)] if a is not None else []
        return dict(header_offset=off,header_bytes=hsize,shader_type=TYPES[typ],target=target,
                    scratch_dw=scratch,embedded_constant_dqw=constant,context_registers=regs(cp,cx),
                    shader_registers=regs(sp,sh),input_semantics=sem(ip,inputs),output_semantics=sem(op,outputs),
                    specials_hex=h[special_p:special_p+special].hex() if special_p is not None else "",
                    user_data=data,header_sha256=sha(h)),None
    except (ValueError,struct.error) as e:return None,str(e)

def scan_file(path,root,hashfn,programs,occurrences):
    stats=Counter()
    if path.stat().st_size==0:return stats
    with path.open("rb") as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as b:
        pos=0
        while True:
            at=b.find(FOOTER,pos)
            if at<0:break
            pos=at+len(FOOTER);stats["footer_markers"]+=1
            entry=decode_footer(b,at)
            if not entry:
                stats["invalid_footer"]+=1;continue
            start=entry["offset"];size=entry["program_bytes"]
            code=b[start:start+size];digest=sha(code);xxh=hashfn.hex(code)
            h,reason=decode_header(b,at+48,entry["binary_bytes"])
            stats["valid_footer"]+=1
            stats["validated_header" if h else "unresolved_header"]+=1
            if reason:stats["header:"+reason]+=1
            item=dict(file=path.relative_to(root).as_posix(),**entry,program_sha256=digest,xxh3=xxh,
                      header=h,header_issue=reason)
            occurrences.append(item)
            # SHA256 indexes distinct code; exact XXH3 matches are checked
            # against SHA256 too. One code can have multiple AGC headers.
            p=programs.setdefault(digest,dict(sha256=digest,xxh3=xxh,program_bytes=size,occurrences=[],types=set(),headers=set()))
            p["occurrences"].append(len(occurrences)-1)
            if h:
                p["types"].add(h["shader_type"]);p["headers"].add(h["header_sha256"])
    return stats

def journal_blocks(path,hashfn):
    known=defaultdict(set);counts=Counter()
    if not path.exists():return known,counts
    with path.open("rb") as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as b:
        if len(b)<32 or u32(b,0)!=8 or b[4:12]!=b"KYPJRNL1" or u32(b,12)!=1:
            raise ValueError("unrecognized journal format")
        at=32
        while at<len(b):
            if at+12>len(b):counts["torn"]+=1;break
            n=u32(b,at)*4;start=at+4;end=start+n
            if end+8>len(b):counts["torn"]+=1;break
            payload=b[start:end];at=end+8
            if hashfn(payload)!=u64(b,end):counts["bad_checksum"]+=1;continue
            tag=payload[:4];counts[tag.decode("ascii",errors="replace")]+=1
            if tag not in (b"STGE",b"STGC"):continue
            try:
                o=20;blocks=[]
                def words():
                    nonlocal o
                    n=u32(payload,o)*4;o+=4
                    if n>len(payload)-o:raise ValueError("bad word count")
                    v=payload[o:o+n];o+=n;return v
                blocks=[words(),words()]
                # ABI-sized recorded input is a padded byte block.
                n=u32(payload,o);o+=4+(n+3)//4*4+4
                for stride,mask in ((8,0x7fffffff),(10,0xffffffff),(4,0xffffffff)):
                    count=u32(payload,o)&mask
                    if count>4096:raise ValueError("bad specialization count")
                    o+=4+count*stride*4
                o+=16
                if tag==b"STGC":
                    count=u32(payload,o);o+=4
                    if not 0<count<=64:raise ValueError("bad callee count")
                    blocks.extend(words() for _ in range(count))
                if o!=len(payload):raise ValueError("trailing or missing stage fields")
                for block in blocks:
                    if block:known[hashfn.hex(block)].add(sha(block))
            except (ValueError,struct.error):
                counts["invalid_stage"]+=1
    return known,counts

def select_files(root,all_data):
    if all_data:
        files=[p for p in root.rglob("*") if p.is_file() and not p.is_symlink() and not any(x.startswith(("_",".")) for x in p.relative_to(root).parts)]
    else:
        files=[p for p in root.glob("*.prx") if p.is_file()]+[root/"eboot.bin",root/"toc",root/"dag"]
        for name in ("material","materialgraph","visualeffect","config","userinterface","nodegraph"):
            files.extend(root.glob("d/*/"+name))
    return sorted(set(p for p in files if p.is_file()),key=lambda p:(p.name not in ("material","materialgraph"),p.stat().st_size,str(p)))

def atomic_json(path,data):
    temp=path.with_suffix(path.suffix+".tmp")
    temp.write_text(json.dumps(data,indent=2,sort_keys=True)+"\n",encoding="utf-8")
    os.replace(temp,path)

def discover(args,hashfn):
    root=args.game.resolve();out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    journal=args.journal.resolve()
    journal_digest=sha(journal.read_bytes())
    known,counts=journal_blocks(journal,hashfn)
    print("Journal frames",dict(counts),"unique code hashes",len(known),flush=True)
    if counts["bad_checksum"] or counts["invalid_stage"] or counts["torn"]:
        raise ValueError("journal validation failed; refusing misleading coverage report")
    programs={};occurrences=[];files=[];start=time.monotonic()
    for path in select_files(root,args.all_game_data):
        stats=scan_file(path,root,hashfn,programs,occurrences)
        f=dict(file=path.relative_to(root).as_posix(),bytes=path.stat().st_size,mtime_ns=path.stat().st_mtime_ns,counts=dict(stats))
        files.append(f)
        print(f["file"],f["bytes"],dict(stats),flush=True)
    known_matches=0;new_header=0;types=Counter();seen_hash=set()
    for p in programs.values():
        p["known_journal_code"]=p["sha256"] in known.get(p["xxh3"],set())
        if p["known_journal_code"]:known_matches+=1;seen_hash.add(p["xxh3"])
        elif p["headers"]:new_header+=1
        p["types"]=sorted(p["types"]);p["headers"]=sorted(p["headers"])
        for typ in p["types"]:types[typ]+=1
    if sha(journal.read_bytes())!=journal_digest:raise ValueError("journal changed during scan; close the emulator")
    result=dict(schema=1,game=str(root),journal=str(journal),journal_sha256=journal_digest,
                scope="all non-hidden game files" if args.all_game_data else "targeted material, materialgraph, visualeffect, config, UI, nodegraph and top-level binaries",
                files=files,programs=list(programs.values()),occurrences=occurrences)
    summary=dict(scanned_files=len(files),scanned_bytes=sum(f["bytes"] for f in files),
                 occurrences=len(occurrences),unique_programs=len(programs),unique_validated_header_programs=sum(bool(p["headers"]) for p in programs.values()),
                 validated_header_occurrences=sum(o["header"] is not None for o in occurrences),
                 journal_unique_code_hashes=len(known),journal_matching_hashes=len(seen_hash),
                 known_unique_programs=known_matches,new_unique_programs=len(programs)-known_matches,
                 new_unique_programs_with_header=new_header,shader_type_counts=types,
                 journal_frames=dict(counts),elapsed_seconds=round(time.monotonic()-start,2))
    result["summary"]=summary
    atomic_json(out/"catalog.json",result)
    atomic_json(out/"summary.json",summary)
    print(json.dumps(summary,indent=2),flush=True)

def extract(args,hashfn):
    catalog=json.loads(args.catalog.read_text(encoding="utf-8"))
    matches=[p for p in catalog["programs"] if p["sha256"]==args.id or p["xxh3"]==args.id.lower().removeprefix("0x")]
    if len(matches)!=1:raise ValueError("program identifier is missing or ambiguous")
    p=matches[0]
    root=Path(catalog["game"]).resolve()
    options=[catalog["occurrences"][i] for i in p["occurrences"]]
    e=next((x for x in options if x["header"]),options[0])
    file=(root/e["file"]).resolve()
    if not file.is_relative_to(root):raise ValueError("catalog path escapes game root")
    with file.open("rb") as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as b:
        actual=decode_footer(b,e["footer_offset"])
        if not actual or any(actual[k]!=e[k] for k in actual):raise ValueError("footer changed")
        code=b[e["offset"]:e["offset"]+e["program_bytes"]]
        if sha(code)!=p["sha256"] or hashfn.hex(code)!=p["xxh3"]:raise ValueError("program changed")
        h,reason=decode_header(b,e["footer_offset"]+48,e["binary_bytes"])
        if e["header"]!=h:raise ValueError("AGC header changed")
        args.output.mkdir(parents=True,exist_ok=True)
        dest=args.output/p["sha256"];dest.mkdir(exist_ok=True)
        (dest/"program.bin").write_bytes(code)
        (dest/"shader-binary.bin").write_bytes(b[e["offset"]:e["footer_offset"]+48])
        if h:(dest/"agc-header.bin").write_bytes(b[h["header_offset"]:h["header_offset"]+h["header_bytes"]])
        atomic_json(dest/"metadata.json",e)
        print("Extracted validated program",p["xxh3"],"to",dest)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--hash-lib",required=True,type=Path)
    sub=p.add_subparsers(dest="cmd",required=True)
    d=sub.add_parser("scan");d.add_argument("--game",type=Path,required=True);d.add_argument("--journal",type=Path,required=True);d.add_argument("--output",type=Path,required=True);d.add_argument("--all-game-data",action="store_true")
    e=sub.add_parser("extract");e.add_argument("--catalog",type=Path,required=True);e.add_argument("--id",required=True);e.add_argument("--output",type=Path,required=True)
    args=p.parse_args();hashfn=Hash(args.hash_lib)
    if args.cmd=="scan":discover(args,hashfn)
    else:extract(args,hashfn)

if __name__=="__main__":main()
