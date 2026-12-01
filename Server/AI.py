from pathlib import Path
from dataclasses import dataclass
import threading
import time
import math
import uuid
import subprocess
import cv2
import numpy as np
import os
import torch
from model import AudioVideoFusion


ROOT = Path(__file__).resolve().parent
DEVICE = "cuda" if torch.cuda.is_available() else "cpu"
# nhãn 1 : start từ idx 0
# nhãn 2 : start từ idx 30
BAT_DAU = {1: 0, 2: 30}
SO_VIDEO_MOI_NHAN = 30
CLASSES = ("WEAK", "MEDIUM", "STRONG")
CLIP_SECONDS = 2.0
WINDOW_SECONDS = 2.0
PLAYBACK_STALE_SECONDS = 3.0
MAX_RESULT_LAG_SECONDS = 4.0
THU_TU = {
    1: [("STRONG", 5), ("MEDIUM", 5), ("WEAK", 10)],
    2: [("STRONG", 3), ("MEDIUM", 3),
        ("STRONG", 3), ("MEDIUM", 3), ("WEAK", 10)]}
# Input fuzzy
SERVO_STRONG = 80
SERVO_MEDIUM = 50
SERVO_WEAK = 10
os.environ["PATH"] = (
    str(ROOT.parent / "bin")
    + os.pathsep
    + os.environ.get("PATH", "")
)
# output path folder chua data cua nhan
def thu_muc(nhan):
    ten = nhan.lower()
    return ROOT / "dataset" / ten

# output d/s tên file video theo thứ tự 
def danh_sach_video(nhan):
    videos = list((thu_muc(nhan) / "video").glob("*.mp4"))
    import re
    def key(path):
        return [int(x) if x.isdigit() else x.lower()
                for x in re.split(r"(\d+)", path.name)]

    return sorted(videos, key=key)

# Output : (video, audio, nhan_thu_muc)
#  [("video1.mp4", "audio1.wav", "STRONG"),
#     ("video2.mp4", "audio2.wav", "MEDIUM"),
#     ("video3.mp4", "audio3.wav", "WEAK")]
def chon_video(buoi):
    vi_tri = BAT_DAU[buoi]
    da_lay = {"STRONG": 0, "MEDIUM": 0, "WEAK": 0}
    nguon = {}
    # chia video cho từng buổi 
    for nhan in da_lay:
        tat_ca = danh_sach_video(nhan)
        nguon[nhan] = tat_ca[vi_tri:vi_tri + SO_VIDEO_MOI_NHAN]

    playlist = []
    for nhan, so_luong in THU_TU[buoi]:
        bat_dau = da_lay[nhan] # lấy idx đã lấy của nhãn này
        nhom = nguon[nhan][bat_dau:bat_dau + so_luong]
        if len(nhom) != so_luong:
            raise ValueError(
                f"Buoi {buoi} thieu video {nhan}: can {so_luong} clip "
                f"tu vi tri {vi_tri + bat_dau + 1}"
            )
        # dựa theo tên video để tìm audio tương ứng
        for video in nhom:
            audio = thu_muc(nhan) / "audio" / (video.stem + ".wav")
            if not audio.is_file():
                raise FileNotFoundError(f"Khong tim thay audio: {audio}")
            playlist.append((video, audio, nhan))

        da_lay[nhan] += so_luong

    return playlist


def Model(path):
    weights = torch.load(path, map_location="cpu", weights_only=True)
    for key in ("model_state_dict", "state_dict", "model"):
        if isinstance(weights, dict) and isinstance(weights.get(key), dict):
            weights = weights[key]
            break
    if weights and all(k.startswith("module.") for k in weights):
        weights = {k.removeprefix("module."): v for k, v in weights.items()}

    model = AudioVideoFusion()
    model.load_state_dict(weights, strict=True)
    return model.to(DEVICE).eval()


#z = (w1*z1 + w2*z2 + w3*z3) / (w1+w2+w3) 
def Result(ti_le):
    strong = float(ti_le["STRONG"])
    medium = float(ti_le["MEDIUM"])
    weak = float(ti_le["WEAK"])

    servo = round(strong * SERVO_STRONG + medium * SERVO_MEDIUM + weak * SERVO_WEAK)
    ti_le = {"STRONG": strong, "MEDIUM": medium, "WEAK": weak}
    nhan = max(ti_le, key=ti_le.get)

    return {
        "level": nhan,
        "confidence": float(round(ti_le[nhan] * 100)),
        "servo_pct": int(servo),
        "probabilities": {k: round(v * 100, 1) for k, v in ti_le.items()},
    }


# Ban dau chua co ket qua AI: STRONG 90%, MEDIUM 9%, WEAK 1%.
DU_DOAN_BAN_DAU = Result({"STRONG": .90, "MEDIUM": .09, "WEAK": .01})


def Read_Video_Audio(media_file, bat_dau, do_dai=2.0):
    if bat_dau < 0 or do_dai <= 0:
        raise ValueError("Khoang thoi gian cua so khong hop le")

    cap = cv2.VideoCapture(str(media_file))
    if not cap.isOpened():
        raise ValueError(f"Khong mo duoc video: {media_file}")
    try:
        fps = cap.get(cv2.CAP_PROP_FPS)
        if fps <= 0:
            raise ValueError("Video khong co FPS hop le")
        frames = []
        # Chon 4 moc trai deu TRONG cua so 2s vua duoc phat.
        for j in range(4):
            t = bat_dau + (j + 0.5) * do_dai / 4
            cap.set(cv2.CAP_PROP_POS_FRAMES, int(t * fps))
            ok, frame = cap.read()
            if not ok:
                raise ValueError(f"Khong doc duoc frame tai {t:.2f}s")
            frames.append(cv2.cvtColor(cv2.resize(frame, (224, 224)), cv2.COLOR_BGR2RGB))
    finally:
        cap.release()

    video_data = np.stack(frames).transpose(0, 3, 1, 2).astype(np.float32)[None] / 255.0 #  đổi sang [Frame,Channel,Height,Width]

    raw = subprocess.check_output([
        "ffmpeg", "-nostdin", "-v", "error", "-ss", f"{bat_dau:.3f}",
        "-i", str(media_file), "-t", f"{do_dai:.3f}",
        "-vn", "-ac", "1", "-ar", "32000", "-f", "f32le", "-"
    ]) # output 32K sample với kdl bytes
    song = np.frombuffer(raw, dtype="<f4") # chuyển bytes sang float
    
    if len(song) < 63000:
        raise ValueError(f"Cua so audio thieu du lieu: {len(song)} samples")
    song = np.pad(song[:64000], (0, max(0, 64000 - len(song)))).copy()[None] # nếu chưa đủ 64k thì thêm phần thiếu để fit shape
    return torch.from_numpy(video_data), torch.from_numpy(song)


def Predict(model, media_file, bat_dau, classes):
    frames, wave = Read_Video_Audio(media_file, bat_dau, 2.0)
    with torch.inference_mode():
        probs, valid = model(frames.to(DEVICE), wave.to(DEVICE))
        
    if (probs.shape != (1, 3) or not valid[0].item() or not torch.isfinite(probs).all()):
        raise ValueError("Model tra ket qua Fusion khong hop le")
    
    ti_le = {classes[i]: float(probs[0, i]) for i in range(3)}
    return Result(ti_le)
# ghép clip audio+sound của từng clip lại , output = video đã ghép và nguồn
def ghep_video(video, audio, output):
    dau_vao = output.with_suffix(".txt")
    ten_nguon = str(video.resolve()) + " | " + str(audio.resolve())
    # tránh file bị sửa
    if (output.exists() and dau_vao.exists()
            and dau_vao.read_text(encoding="utf-8") == ten_nguon
            and output.stat().st_mtime >= max(video.stat().st_mtime, audio.stat().st_mtime)):
        return

    subprocess.run([
        "ffmpeg", "-y", "-v", "error", "-i", str(video), "-i", str(audio),
        "-map", "0:v:0", "-map", "1:a:0", "-t", "2",
        "-vf", "tpad=stop_mode=clone:stop_duration=2,"
               "scale=640:360:force_original_aspect_ratio=decrease,"
               "pad=640:360:(ow-iw)/2:(oh-ih)/2,fps=25",
        "-af", "apad", "-c:v", "libx264", "-pix_fmt", "yuv420p",
        "-c:a", "aac", "-ac", "1", "-ar", "32000",
        "-movflags", "+faststart", str(output)
    ], check=True)
    dau_vao.write_text(ten_nguon, encoding="utf-8")

# output path video đã ghép
def Ghep_Videos(buoi, playlist):
    folder = ROOT / "demo_media" / f"buoi{buoi}"
    folder.mkdir(parents=True, exist_ok=True)
    clips = []

    for i, (video, audio, _) in enumerate(playlist):
        output = folder / f"{i:02d}.mp4"
        ghep_video(video, audio, output)
        clips.append(output)

    full = ROOT / "demo_media" / f"buoi{buoi}.mp4"
    if full.exists() and full.stat().st_mtime >= max(p.stat().st_mtime for p in clips):
        return full

    ds = folder / "concat.txt"
    ds.write_text("".join(f"file '{p.name}'\n" for p in clips), encoding="utf-8")
    try:
        subprocess.run([
            "ffmpeg", "-y", "-v", "error", "-f", "concat", "-safe", "0",
            "-i", str(ds), "-c", "copy", "-movflags", "+faststart", str(full)
        ], check=True)
    finally:
        ds.unlink(missing_ok=True)
    return full


@dataclass
class Session:
    number: int
    boot: int
    buoi: int
    run_id: str
    started: float
    last_http: float
    played: float = 0.0
    last_playback: float = 0.0
    result: dict | None = None
    window_end: float = 0.0
    last_end: float = 0.0
    error: str = ""
    stopped: bool = False


class AI:
    def __init__(self, checkpoint="best.pt", session_timeout=10.0):
        if session_timeout <= 0:
            raise ValueError("session_timeout must be positive")
        self.model = Model(ROOT / checkpoint)
        self.playlists = {b: chon_video(b) for b in (1, 2)}
        self.media = {b: Ghep_Videos(b, p) for b, p in self.playlists.items()}
        self.buoi = 1
        self.session_timeout = session_timeout
        self._session = None
        self._retired_key = None
        self._cv = threading.Condition()
        self._closed = False
        self._worker = threading.Thread(target=self._run, name="AI-worker", daemon=True)
        self._worker.start()

    def close(self):
        with self._cv:
            self._closed = True
            self._cv.notify_all()

    def _duration(self, buoi):
        return len(self.playlists[buoi]) * CLIP_SECONDS

    def _expire(self, now):
        s = self._session
        if s and now - s.last_http > self.session_timeout:
            s.stopped = True

    def choose(self, buoi):
        with self._cv:
            self._expire(time.monotonic())
            if self._session and not self._session.stopped:
                return False
            self.buoi = buoi
            if self._session:
                self._retired_key = (self._session.number, self._session.boot)
            self._session = None
            self._cv.notify_all()
            return True

    def media_file(self, buoi):
        return self.media[buoi]
    # chủ yếu để gán đọc giây video hiện tại
    def playback(self, session, run_id, position):
        with self._cv:
            now = time.monotonic()
            self._expire(now)
            s = self._session
            if not s or s.stopped or s.number != session or s.run_id != run_id:
                return False
            duration = self._duration(s.buoi)
            if not math.isfinite(position) or not 0 <= position <= duration + 0.5:
                return False
            # Request den muon khong duoc tua lui dong ho AI.
            if position >= s.played:
                s.played = min(position, duration)
                s.last_playback = now
                self._cv.notify_all()
            return True

    def _status(self, now):
        # Chi goi khi dang giu _cv.
        self._expire(now)
        s = self._session
        buoi = s.buoi if s else self.buoi
        total = len(self.playlists[buoi])
        elapsed = s.played if s else 0.0
        finished = bool(s and elapsed >= self._duration(buoi) - 0.03)
        running = bool(s and not s.stopped)
        result = s.result if s and s.result else DU_DOAN_BAN_DAU
        pending = not (s and s.result)
        end = s.window_end if s and s.result else None
        lag = max(0.0, elapsed - (end or 0.0))
        no_playback = bool(running and not finished and
                           now - (s.last_playback or s.started) > PLAYBACK_STALE_SECONDS)
        stale = bool(running and not finished and
                     (no_playback or lag > MAX_RESULT_LAG_SECONDS))
        if finished:
            result = {"level": "WEAK", "confidence": 100.0, "servo_pct": 0,
                      "probabilities": {"STRONG": 0, "MEDIUM": 0, "WEAK": 100}}
            pending = False
        elif not running:
            result = {"level": "NONE", "confidence": 0, "servo_pct": 0,
                      "probabilities": {"STRONG": 0, "MEDIUM": 0, "WEAK": 0}}
            pending = False
        index = min(total - 1, int(elapsed / CLIP_SECONDS))
        return {**result, "session": s.number if s else None,
                "run_id": s.run_id if s else None, "buoi": buoi,
                "elapsed": round(elapsed, 3), "index": index, "total": total,
                "video": self.playlists[buoi][index][0].name if s else "",
                "active": running and not finished, "running": running,
                "pending": pending, "finished": finished,
                "stopped": bool(s and s.stopped),
                "window_start": round(end - WINDOW_SECONDS, 3) if end is not None else None,
                "window_end": round(end, 3) if end is not None else None,
                "lag": round(lag, 3), "no_playback": no_playback,
                "stale": stale, "error": s.error if s else ""}

    def status(self):
        with self._cv:
            return self._status(time.monotonic())
    # kiểm tra tính hợp lệ của dữ liệu trước khi dự đoán
    def feeding(self, session, boot):
        with self._cv:
            now = time.monotonic()
            self._expire(now)
            s = self._session
            if (session, boot) == self._retired_key:
                return None
            if s is None or (s.number, s.boot) != (session, boot):
                if s:
                    self._retired_key = (s.number, s.boot)
                s = Session(session, boot, self.buoi, uuid.uuid4().hex, now, now)
                self._session = s
            elif s.stopped:
               
                return None
            s.last_http = now
            self._cv.notify_all()
            data = self._status(now)
            if data["stale"] or data["no_playback"]:
                return None
            return {k: data[k] for k in ("session", "level", "confidence", "servo_pct")}

    def _run(self):
        while True:
            with self._cv:
                if self._closed:
                    return
                self._expire(time.monotonic())
                s = self._session
                if not s or s.stopped or s.played >= self._duration(s.buoi) - 0.03:
                    self._cv.wait(timeout=0.25)
                    continue
                end = s.played
                if end < WINDOW_SECONDS or end <= s.last_end:
                    self._cv.wait(timeout=0.25)
                    continue
                s.last_end = end
            # Khong giu khoa trong luc doc media va chay model.
            try:
                result = Predict(self.model, self.media[s.buoi], end - WINDOW_SECONDS, CLASSES)
                error = ""
            except Exception as exc:
                result, error = None, str(exc)
            with self._cv:
                self._expire(time.monotonic())
                if self._session is not s or s.stopped or self._closed:
                    continue
                s.error = error
                if result is not None:
                    s.result, s.window_end = result, end
                    print(f"AI {s.number}: {end-WINDOW_SECONDS:.1f}-{end:.1f}s "
                          f"{result['level']} | servo={result['servo_pct']}%", flush=True)
