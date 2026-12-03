"""Exercise two independent OWT Session processes. Only the control pipe uses stdin."""
import argparse
import difflib
import json
import queue
import socket
import statistics
import subprocess
import threading
import time
from contextlib import contextmanager
from pathlib import Path


SHARED_PRE, SHARED_POST, MIX, CAPTURE_PRE, SEND_PCM, RECEIVE_PCM = range(6)
SEND_PIXELS, RECEIVE_PIXELS, SEND_ENCODED, RECEIVE_ENCODED, DROP, MARKER = range(6, 12)
AUDIO_OBSERVER, DROP_RX, ALGO_AUDIO, ALGO_VIDEO = range(12, 16)


class Endpoint:
    def __init__(self, args, role, port, label, custom=False):
        command = [args.probe, "--role", role, "--port", str(port)]
        for key in ("algorithms", "dll", "models"):
            if getattr(args, key):
                command += ["--" + key, getattr(args, key)]
        if custom:
            command += ["--echo", "custom"]
        self.log = open(args.output / (label + "-" + role + ".log"), "w", encoding="utf-8")
        self.proc = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=self.log, text=True, encoding="utf-8", errors="replace")
        self.mail = queue.Queue()
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        try:
            for line in self.proc.stdout:
                if line.startswith("LAB "):
                    self.mail.put(json.loads(line[4:]))
                else:
                    self.log.write(line)
        finally:
            self.mail.put(None)

    def ask(self, cmd, expect=True):
        self.proc.stdin.write(cmd + "\n")
        self.proc.stdin.flush()
        try:
            r = self.mail.get(timeout=40)
        except queue.Empty:
            raise RuntimeError("Endpoint did not answer: " + cmd)
        if r is None:
            raise RuntimeError(f"Endpoint exited {self.proc.poll()} during {cmd}")
        if expect and not r["ok"]:
            raise RuntimeError(f"{cmd}: {r.get('error')}")
        return r

    def hook(self, which, on=True, expect=True):
        return self.ask(f"set {which} {int(on)}", expect)

    def close(self):
        try:
            if self.proc.poll() is None:
                self.ask("quit")
            if self.proc.wait(timeout=12):
                raise RuntimeError("Endpoint returned a nonzero exit code")
        finally:
            if self.proc.poll() is None:
                self.proc.kill()
                self.proc.wait()
            self.reader.join(timeout=3)
            self.log.close()


@contextmanager
def endpoints(args, label, custom=False):
    with socket.socket() as reserved:
        reserved.bind(("127.0.0.1", 0))
        port = reserved.getsockname()[1]
    a = Endpoint(args, "A", port, label, custom)
    try:
        b = Endpoint(args, "B", port, label)
        try:
            yield a, b
        finally:
            b.close()
    finally:
        a.close()


def until(test, a, b, why, timeout=20, allow_error=False):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        x, y = a.ask("read"), b.ask("read")
        if test(x, y):
            return x, y
        if not allow_error and (x["error"] or y["error"]):
            raise RuntimeError(f"{why}: {x['error']} / {y['error']}")
        time.sleep(.09)
    brief = lambda s: {k: s[k] for k in ("state", "error", "audio", "video", "local_rgb", "remote_rgb",
                                        "rms", "acodec", "vcodec", "marked", "restored", "hooks", "log")}
    raise RuntimeError(f"{why} timed out: {brief(x)} / {brief(y)}")


def call(a, b, codec="opus", reverse=False):
    if reverse:
        b.ask("start " + codec)
        time.sleep(.75)
        a.ask("start " + codec)
    else:
        a.ask("start " + codec)
        b.ask("start " + codec)
    return until(lambda x,y: all(s["state"] == "Duplex media active" and s["video"] > 4 and
                                 s["audio"] > 10 for s in (x,y)), a,b,"bidirectional audio/video",55)


def rms(peer, duration=4.0):
    # The repeating stimulus contains a noise-only gap. Cover two complete
    # 2-second cycles and allow already decoded/playout-buffered frames to drain.
    time.sleep(.28)
    values = []
    end = time.monotonic() + duration
    while time.monotonic() < end:
        values.append(peer.ask("read")["rms"])
        time.sleep(.075)
    return statistics.mean(v*v for v in values)**.5


def basic(args, result):
    with endpoints(args,"opus") as (a,b):
        x,y = call(a,b, reverse=True)
        assert min(x["remote_rgb"][0],y["remote_rgb"][0]) > 18, "Synthetic sources lack color"
        b.hook(AUDIO_OBSERVER); b.hook(RECEIVE_ENCODED)
        a.hook(SEND_ENCODED)
        x,y = until(lambda x,y: y["acodec"].lower()=="audio/opus" and y["vcodec"].lower()=="video/vp8"
                    and y["rtpaudio"]>4 and x["sent"]>0 and y["received"]>0,a,b,"RTP observations")
        a.hook(SEND_PIXELS)
        x,y = until(lambda x,y: x["local_rgb"][0]<3 and y["remote_rgb"][0]<5 and
                    x["remote_rgb"][0]>18 and y["local_rgb"][0]>18,a,b,"outbound grayscale isolation")
        result["gray_out"]=[x["local_rgb"][0],y["remote_rgb"][0],x["remote_rgb"][0]]
        a.hook(SEND_PIXELS,False)
        until(lambda x,y:y["remote_rgb"][0]>18,a,b,"outbound color restored")
        b.hook(RECEIVE_PIXELS)
        until(lambda x,y:y["remote_rgb"][0]<5 and x["local_rgb"][0]>18,a,b,"inbound grayscale isolation")
        b.hook(RECEIVE_PIXELS,False)
        until(lambda x,y:y["remote_rgb"][0]>18,a,b,"inbound color restored")
        reference = rms(b)
        a.hook(SEND_PCM)
        x,y = until(lambda x,y:x["hooks"][SEND_PCM][2]>8 and x["hooks"][SEND_PCM][3]>20 and
                    .24<x["hooks"][SEND_PCM][4]/x["hooks"][SEND_PCM][3]<.26,
                    a,b,"outbound PCM gain")
        attenuated=rms(b)
        a.hook(SEND_PCM,False)
        until(lambda x,y:not x["hooks"][SEND_PCM][1],a,b,"detach audio processor")
        recovered=rms(b)
        assert 0 < attenuated < .70*reference and recovered > 1.4*attenuated, (reference,attenuated,recovered)
        result["rx_rms_baseline_cut_restored"]=[reference,attenuated,recovered]
        for p,hook in [(a,SHARED_PRE),(a,SHARED_POST),(b,MIX),(a,CAPTURE_PRE),(b,RECEIVE_PCM)]:
            p.hook(hook)
            last=p.ask("read")["hooks"][hook][2]
            until(lambda x,y:(x if p is a else y)["hooks"][hook][2]>last+6,a,b,f"stage {hook}")
            p.hook(hook,False)
        a.hook(MARKER)
        x,y=until(lambda x,y:x["marked"]>=5 and y["restored"]>=3,a,b,"paired VP8 rewrite")
        before=y["video"]
        x,y=until(lambda x,y:y["video"]>before+5 and y["restored"]>=6 and y["decoded_marked"]>=2,
                  a,b,"decode restored RTP timestamps")
        a.hook(MARKER,False)
        until(lambda x,y:not x["hooks"][MARKER][1],a,b,"stop marking")
        result["marked_restored"]=[x["marked"],y["restored"]]
        result["decoded_marked"]=y["decoded_marked"]
        for p,h in [(a,DROP),(b,DROP_RX)]:
            p.hook(h)
            until(lambda x,y:(x if p is a else y)["hooks"][h][2]>0,a,b,"controlled VP8 delta drop")
            p.hook(h,False)
        b.hook(AUDIO_OBSERVER,False)
        x,y=until(lambda x,y:not y["hooks"][AUDIO_OBSERVER][1],a,b,"encoded observer detached")
        saved,blocks=y["rtpaudio"],y["audio"]
        until(lambda x,y:y["audio"]>blocks+12 and y["rtpaudio"]==saved,a,b,"playout after observer detach")
        a.ask("stop")
        until(lambda x,y:not y["running"] and y["state"]=="Peer disconnected" and not y["error"],
              a,b,"remote acknowledged hangup; no active session")
        b.ask("stop")
        x,y=call(a,b)
        result["reconnected"]=[x["state"],y["state"]]


def algorithms(args,result):
    with endpoints(args,"algorithms") as (a,b):
        call(a,b)
        before=rms(b)
        prior_rx=b.ask("read")["remote_rgb"]
        a.hook(ALGO_VIDEO); a.hook(ALGO_AUDIO)
        x,y=until(lambda x,y:x["hooks"][ALGO_VIDEO][2]>7 and x["hooks"][ALGO_AUDIO][2]>50 and
                  x["hooks"][ALGO_AUDIO][3]>0 and x["hooks"][ALGO_AUDIO][4]!=x["hooks"][ALGO_AUDIO][3],
                  a,b,"AlgorithmsUI native callback results",30)
        after=rms(b)
        active=b.ask("read")["remote_rgb"]
        a.hook(ALGO_AUDIO,False); a.hook(ALGO_VIDEO,False)
        until(lambda x,y:not x["hooks"][ALGO_AUDIO][1] and not x["hooks"][ALGO_VIDEO][1],
              a,b,"detach native algorithms")
        restored=rms(b)
        restored_rx=b.ask("read")["remote_rgb"]
        deviation=max(abs(old-new) for old,new in zip(prior_rx,active))
        assert deviation>2 and max(abs(q-p) for q,p in zip(restored_rx,prior_rx))<deviation, (prior_rx,active,restored_rx)
        assert abs(after-before)>.10*before and abs(before-restored)<abs(before-after), (before,after,restored)
        result.update(rms=[before,after,restored],remote_pixels=[prior_rx,active,restored_rx],
                      audio_hits=x["hooks"][ALGO_AUDIO][2],video_hits=x["hooks"][ALGO_VIDEO][2])


def run_snac(args,result,encoded):
    with endpoints(args,"encoded" if encoded else "snac") as (a,b):
        call(a,b,"encoded" if encoded else "snac")
        for p in [a,b]: p.hook(AUDIO_OBSERVER)
        x,y=until(lambda x,y:all(s["rtpaudio"]>=45 and s["acodec"].lower()=="audio/x-snac"
                                and s["audio"]>=45 for s in (x,y)),a,b,"actual audio/x-snac",30)
        result["sampled_rx_packets"]=[x["rtpaudio"],y["rtpaudio"]]
        result["decoded_rms"]=[rms(a),rms(b)]
        assert min(result["decoded_rms"])>1, "SNAC decoded PCM is silent"
        if encoded:
            assert not a.hook(SEND_PCM, True, False)["ok"]
            matches=[]
            for tx,rx in ((x,y),(y,x)):
                block=difflib.SequenceMatcher(None,tx["txhash"],rx["rxhash"],autojunk=False).find_longest_match()
                assert tx["accepted"]>=30 and block.size>=20, (tx["accepted"], block.size)
                matches.append(block.size)
            result["consecutive_payload_hash_matches_both_directions"]=matches


def snac_effects(args,result):
    with endpoints(args,"snac-effects") as (a,b):
        call(a,b,"snac")
        b.hook(AUDIO_OBSERVER)
        _,baseline=until(lambda x,y:y["acodec"].lower()=="audio/x-snac" and y["rtpaudio"]>=5,
                         a,b,"SNAC receiver ready")
        a.hook(ALGO_AUDIO); a.hook(ALGO_VIDEO)
        x,y=until(lambda x,y:x["hooks"][ALGO_AUDIO][2]>=45 and x["hooks"][ALGO_VIDEO][2]>=8 and
                  y["audio"]>baseline["audio"]+20 and y["video"]>baseline["video"]+4 and
                  y["rms"]>5,a,b,"SNAC with both AlgorithmsUI processors")
        a.hook(ALGO_AUDIO,False); a.hook(ALGO_VIDEO,False)
        _,restored=until(lambda t,s:not t["hooks"][ALGO_AUDIO][1] and not t["hooks"][ALGO_VIDEO][1] and
                         s["rtpaudio"]>y["rtpaudio"]+12,a,b,"SNAC playout after detaching both native processors")
        result.update(codec=y["acodec"],audio_hits=x["hooks"][ALGO_AUDIO][2],
                      video_hits=x["hooks"][ALGO_VIDEO][2],rx_pcm=restored["audio"],
                      rx_video=restored["video"],rx_packets=restored["rtpaudio"])


def negative(args,result):
    with endpoints(args,"mismatch") as (a,b):
        a.ask("start opus"); b.ask("start snac")
        x,y=until(lambda x,y:all(not s["running"] and s["error"] for s in (x,y)),
                  a,b,"codec disagreement",12,True)
        assert any("mismatch" in s["error"] for s in (x,y))
        result["mismatch"]=[x["error"],y["error"]]
    with socket.socket() as occupied:
        occupied.bind(("127.0.0.1",0))
        occupied.listen()
        server=Endpoint(args,"A",occupied.getsockname()[1],"occupied")
        try:
            reply=server.ask("start opus",False)
            assert not reply["ok"] and "listen" in reply["error"],reply
            result["occupied"]=reply["error"]
        finally:
            server.close()


def echo(args,result):
    with endpoints(args,"echo",True) as (a,b):
        call(a,b)
        x,y=until(lambda x,y:x["ec_render"]>15 and x["ec_capture"]>15,a,b,"AEC playout and capture")
        assert not a.hook(CAPTURE_PRE,True,False)["ok"]
        result["capture_render_callbacks"]=[x["ec_capture"],x["ec_render"]]


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe",type=Path,required=True)
    parser.add_argument("--output",type=Path,required=True)
    for key in ("algorithms","dll","models"): parser.add_argument("--"+key,type=Path)
    cases={"opus":basic,"algorithms":algorithms,"snac":lambda a,r:run_snac(a,r,False),
           "encoded":lambda a,r:run_snac(a,r,True),"negative":negative,"echo":echo,"snac-effects":snac_effects}
    parser.add_argument("--case",action="append",choices=cases)
    args=parser.parse_args()
    args.probe=args.probe.resolve(strict=True)
    args.output.mkdir(parents=True,exist_ok=True)
    run=args.case or (["opus","echo"]+(["algorithms"] if args.algorithms else [])+
                      (["snac","encoded","negative"] if args.dll and args.models else [])+
                      (["snac-effects"] if args.algorithms and args.dll and args.models else []))
    report={"passed":False,"cases":{}}
    try:
        for name in run:
            details=report["cases"][name]={"passed":False}
            cases[name](args,details)
            details["passed"]=True
            print("PASS",name,flush=True)
        report["passed"]=True
    except Exception as exc:
        report["error"]=repr(exc)
        raise
    finally:
        (args.output/"report.json").write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding="utf-8")


if __name__=="__main__":
    main()
