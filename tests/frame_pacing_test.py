"""Accounting tests. Synthetic clocks, not measured display performance."""
import runpy
from pathlib import Path

analyze=runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools/frame-pacing.py"))["analyze"]
def trial(hz, offset, seq1=12, seq2=15, flags=7):
    per=round(1e9/hz); a=20_000_000_000; b=a+3*per
    def line(t,k,s=0,x=0,y=0,z=0): return f"FT {t} {k} {s} {x} {y} {z}"
    trace=["rift: frame_trace_v1 stored=6 dropped=0",line(a-per,"paint",44),
           line(a+1,"present",44,a,seq1,flags<<32|per),line(a+round(offset*per),"content",0,1),
           line(b-500_000,"paint",45),line(b-300_000,"submit",45),
           line(b+200_000,"present",45,b,seq2,flags<<32|per)]
    return analyze(trace)
for hz in [60,75,120,144,165,240,260]:
    active=trial(hz,.2); late=trial(hz,2.4); soft=trial(hz,.2,0,0,0)
    assert active["vblank"]["unserved_slots_with_observed_demand"]==2
    assert late["vblank"]["skipped_slots_without_proven_ready_content"]==2
    assert not soft["vblank"].get("unserved_slots_with_observed_demand")
    assert active["stages"]["interval_with_early_demand"]["n"]==1
    assert late["stages"]["interval_without_observed_early_demand"]["n"]==1
    assert soft["stages"]["renderer_timer_duration"]["n"]==0
print("PASS: known versus unknown VBlank and idle/active accounting at seven refresh rates")
