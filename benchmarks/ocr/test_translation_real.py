"""Short local smoke of the actual M2M100 INT8 worker using only invented text.
No network requests, no phone, no user data. Not a translation quality benchmark.
"""
import argparse
import json
from pathlib import Path
import statistics
import subprocess
import sys
import time
from evaluate_worker import ProcessUsage, percentile95

CASES = [
    ("en","vi","Please connect your phone to the computer.",()),
    ("zh","vi","请检查网络连接。",()),
    ("ja","vi","設定を保存しました。",()),
    ("ko","vi","연결이 완료되었습니다.",()),
    ("en","de","The settings have been saved.",()),
    ("en","vi","Open https://example.com and enter code AB-123.\nYour balance is $42.50.",("https://example.com","AB-123","$42.50")),
]

def main():
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model",type=Path,required=True)
    parser.add_argument("--runtime",type=Path,required=True)
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    runner=Path(__file__).resolve().parents[2]/"app"/"ocr-worker"/"translate.py"
    rows=[]
    for source,target,text,protected in CASES:
        start=time.perf_counter()
        p=subprocess.Popen([sys.executable,"-I","-B","-S",str(runner),"--runtime-dir",str(args.runtime.resolve()),
          "--model",str(args.model.resolve()),"--source",source,"--target",target],
          stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,
          creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
        usage=ProcessUsage(p)
        try:
            try:
                data,err=p.communicate(text.encode("utf-8"),timeout=12)
            except subprocess.TimeoutExpired:
                p.kill()
                data,err=p.communicate()
        finally:
            peak,cpu=usage.finish()
        elapsed=(time.perf_counter()-start)*1000
        try:
            result=data.decode("utf-8","strict")
        except UnicodeError:
            result=""
        ok=(p.returncode==0 and result.strip() and not err and result!=text
            and result.count("\n")==text.count("\n") and all(token in result for token in protected))
        rows.append({"source":source,"target":target,"synthetic_input":text,"synthetic_output":result,
                     "passed":bool(ok),"returncode":p.returncode,"elapsed_ms":elapsed,"peak_working_set_mib":peak,"cpu_ms":cpu,
                     "protected_preserved":all(token in result for token in protected)})
        print(source+"->"+target, "PASS" if ok else "FAIL", round(elapsed), "ms", repr(result),flush=True)
    report={"fixture_only":True,"cases":rows,"passed":sum(x["passed"] for x in rows),"total":len(rows),
            "median_ms":statistics.median(x["elapsed_ms"] for x in rows),
            "p95_ms":percentile95([x["elapsed_ms"] for x in rows]),
            "peak_ram_mib":max((x["peak_working_set_mib"] or 0 for x in rows)),
            "note":"One-shot process incl model load; first filesystem cache uncontrolled; no device capture or bilingual acceptance."}
    with args.out.open("x",encoding="utf-8") as f:json.dump(report,f,indent=2,ensure_ascii=False)
    print(json.dumps({k:v for k,v in report.items() if k!="cases"},ensure_ascii=False))
    sys.exit(0 if report["passed"]==report["total"] else 1)

if __name__=="__main__":
    main()
