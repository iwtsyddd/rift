#!/usr/bin/env python3
"""Read Rift's local RIFT_FRAME_TRACE=1 log. No external dependencies."""
import argparse
import json
import math
from pathlib import Path
import re
from collections import Counter, defaultdict

def quantiles(ns):
    if not ns:
        return {"n": 0}
    vs = sorted(ns)
    return {"n": len(vs), **{k: round(vs[math.ceil(q*len(vs))-1]/1e6, 4)
            for k, q in [("p50_ms",.5),("p95_ms",.95),("p99_ms",.99),
                         ("p99.9_ms",.999),("max_ms",1.)]}}

def analyze(lines):
    vals=defaultdict(list); events=Counter(); ready=None; frame=None; active_axis=None
    frames={}; shown=[]; last_paint=None; schedules=[]; cb=0; marker=None; lost=None; first_damage=None
    for line in lines:
        if line.startswith("rift: frame_trace_v1 "):
            if marker is not None: raise ValueError("use one output/run per file")
            marker=line.strip(); lost=int(re.search(r'dropped=(\d+)',line)[1])
        if not line.startswith("FT "): continue
        _, t, kind, seq, a, b, c=line.split()
        t,seq,a,b,c=map(int,(t,seq,a,b,c)); events[kind]+=1
        if kind=="axis":
            active_axis=t
            if first_damage is None or t-first_damage>200_000_000: first_damage=t
        elif kind=="content" and a:
            if ready is None: ready=t
            if first_damage is not None:
                if t-first_damage <= 200_000_000: vals["axis_to_next_visible_content"].append(t-first_damage)
                first_damage=None
        elif kind=="animation":
            if last_paint is not None: frames[last_paint]["continues_animation"]=True
            if ready is None: ready=t
        elif kind in ("needs","request"):
            if not schedules: schedules.append(t)
        elif kind=="frame":
            frame=t;last_paint=None
            if schedules: vals["request_to_frame"].append(t-schedules[0]); schedules.clear()
        elif kind=="paint":
            last_paint=seq
            frames[seq]={"ready": ready, "paint":t, "frame":frame,
                         "recent_scroll": active_axis is not None and t-active_axis<=200_000_000}
            if ready is not None: vals["observed_demand_to_paint"].append(t-ready)
            if frame is not None: vals["frame_to_paint"].append(t-frame)
            ready=None
        elif kind=="submit" and seq in frames:
            f=frames[seq]; f["submit"]=t; vals["paint_to_submission"].append(t-f["paint"])
        elif kind=="callbacks": cb+=a
        elif kind=="gpu_duration": vals["renderer_timer_duration"].append(a)
        elif kind=="fence" and seq in frames:
            f=frames[seq]
            if a and a>=f["paint"]: vals["paint_to_buffer_fence_signal"].append(a-f["paint"])
            if b and t>=f["paint"]: vals["paint_to_buffer_ready_observed"].append(t-f["paint"])
        elif kind=="present":
            f=frames.get(seq)
            if not f or not a: continue
            # 't' is event receipt on the compositor clock; 'when' is backend feedback.
            # Don't use a different clock for a latency number.
            comparable=-1_000_000<=t-a<=30_000_000_000
            f.update(when=a, vseq=b, refresh=c&0xffffffff, flags=c>>32, comparable=comparable)
            if comparable and t>=a: vals["presentation_to_dispatch"].append(t-a)
            if comparable and "submit" in f and a>=f["submit"]: vals["submission_to_presentation"].append(a-f["submit"])
            shown.append(f)
    if marker is None: raise ValueError("no completed RIFT_FRAME_TRACE=1 run in this log")
    # Keep feedback order. Don't join over rollbacks/virtual clock discontinuities.
    slots=Counter(); worst=[]
    for prev,f in zip(shown,shown[1:]):
        dt=f["when"]-prev["when"]
        if dt<=0: slots["clock_discontinuities"]+=1; continue
        vals["interval_all"].append(dt)
        if prev.get("continues_animation"): vals["interval_compositor_animation"].append(dt)
        if f["recent_scroll"]: vals["interval_near_scroll_not_necessarily_active"].append(dt)
        period=prev["refresh"]
        if (not period or f["refresh"]!=period or not f["comparable"] or not prev["comparable"]):
            slots["intervals_without_stable_refresh_or_clock"]+=1; continue
        # A visible root content or compositor animation demand is evidence, not a claim
        # about a particular input's destination or time spent inside the client.
        early=f["ready"] is not None and f["ready"]<=prev["when"]+period
        vals["interval_with_early_demand" if early else "interval_without_observed_early_demand"].append(dt)
        before=f["ready"]-prev["when"] if f["ready"] is not None else None
        # Real missed opportunities require hardware vsync + completion + seq.
        # The flags and both sequence/timestamp deltas must agree. VRR/unknown
        # cadence or a mode change cannot turn an estimated period into a deadline.
        diff=(f["vseq"]-prev["vseq"])&0xffffffff
        if (not f["vseq"] or not prev["vseq"] or (f["flags"]&5)!=5 or (prev["flags"]&5)!=5
            or not 1<=diff<1024 or abs(dt-diff*period)>min(period//3,2_000_000)):
            slots["intervals_without_vblank_evidence"]+=1; continue
        slots["intervals_with_vblank_evidence"]+=1
        # Leave 1/10 refresh headroom: sub-deadline arrival alone isn't a missed frame.
        for n in range(1,diff):
            if before is not None and before<=n*period-period//10: slots["unserved_slots_with_observed_demand"]+=1
            else: slots["skipped_slots_without_proven_ready_content"]+=1
        if diff>1: worst.append({"gap_ms":round(dt/1e6,3),"retrace_delta":diff,
                  "first_demand_after_previous_ms":None if before is None else round(before/1e6,3)})
    keys=("interval_all","interval_compositor_animation","interval_near_scroll_not_necessarily_active","interval_with_early_demand",
          "interval_without_observed_early_demand","axis_to_next_visible_content","request_to_frame",
          "observed_demand_to_paint","frame_to_paint","paint_to_submission","submission_to_presentation",
          "presentation_to_dispatch","renderer_timer_duration","paint_to_buffer_fence_signal","paint_to_buffer_ready_observed")
    return {"trace":marker,"complete":not lost,"events":dict(events),"frame_callbacks_pending_at_dispatch":cb,
        "stages":{k:quantiles(vals[k]) for k in keys},
        "vblank":dict(slots),"worst_correlated_gaps":sorted(worst,key=lambda x:-x["gap_ms"])[:5]}

if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument("log",type=Path);args=ap.parse_args()
    with args.log.open(errors="replace") as f: print(json.dumps(analyze(f),indent=2))
