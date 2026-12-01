"""
Run the ESP-NN ablation on the ESP32-S3 automatically.

For each run it: sets the switches in esp_nn_ablation.h, compiles serial_classifier
from scratch with arduino-cli, uploads it, streams the 239 test images with
send_images.py, and saves the CSV. At the end it compares every CSV with V2.csv.

Usage (from this folder, Serial Monitor closed):
    python run_ablasi.py --port COM5 --folder "D:\\path\\to\\test_images"

Options:
    --runs C1 C2 C3        which runs to do (default: C1 C2 C3, the CONV_2D check)
                           R0..R5 are the earlier per-operator ablation runs
    --cli PATH             path to arduino-cli.exe if it is not found automatically
"""
import argparse, os, shutil, subprocess, sys, time, glob

HERE = os.path.dirname(os.path.abspath(__file__))

# switches: CONV, DEPTHWISE, ADD, SOFTMAX, FC (1 = ESP-NN, 0 = reference kernel),
#           CONV_CHECK (compare each CONV_2D with the reference), CONV_EDGE_FIX
RUNS = {
    "R0": ((0, 0, 0, 0, 0, 0, 0), "S3_R0_ref.csv"),
    "R1": ((0, 1, 1, 1, 1, 0, 0), "S3_R1_noconv.csv"),
    "R2": ((1, 0, 1, 1, 1, 0, 0), "S3_R2_nodw.csv"),
    "R3": ((1, 1, 0, 1, 1, 0, 0), "S3_R3_noadd.csv"),
    "R4": ((1, 1, 1, 0, 1, 0, 0), "S3_R4_nosoftmax.csv"),
    "R5": ((1, 1, 1, 1, 1, 0, 0), "S3_R5_ulang.csv"),
    "C1": ((1, 1, 1, 1, 1, 1, 0), "S3_C1_check.csv"),      # check, no fix: finds the faulty layer
    "C2": ((1, 1, 1, 1, 1, 1, 1), "S3_C2_check_fix.csv"),  # check with fix: should show no difference
    "C3": ((1, 1, 1, 1, 1, 0, 1), "S3_C3_fix.csv"),        # fix only: final accuracy and speed
}

# ESP32S3 Dev Module, OPI PSRAM, 16 MB flash, Huge APP, USB CDC On Boot disabled (COM/UART port)
FQBN = ("esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,PartitionScheme=huge_app,"
        "CDCOnBoot=default,FlashMode=qio")

HEADER = """// ESP-NN per-operator ablation switches (diagnosis on ESP32-S3)
// 1 = use the ESP-NN optimised kernel (SIMD on ESP32-S3) for this operator
// 0 = use the TensorFlow Lite Micro reference kernel
#pragma once
#define ABL_ESPNN_CONV        {}
#define ABL_ESPNN_DEPTHWISE   {}
#define ABL_ESPNN_ADD         {}
#define ABL_ESPNN_SOFTMAX     {}
#define ABL_ESPNN_FC          {}
// 1 = compare every ESP-NN CONV_2D call with the reference kernel (slow, diagnosis only)
#define ABL_CONV_CHECK        {}
// 1 = pad the input explicitly when SAME padding is asymmetric (fixes the S3 edge bug)
#define ABL_CONV_EDGE_FIX     {}
"""


def find_cli(user_path):
    if user_path:
        return user_path
    cands = [shutil.which("arduino-cli")]
    for base in (os.environ.get("ProgramFiles", r"C:\Program Files"),
                 os.environ.get("LOCALAPPDATA", ""),
                 os.path.join(os.environ.get("LOCALAPPDATA", ""), "Programs")):
        cands.append(os.path.join(base, "Arduino IDE", "resources", "app", "lib", "backend", "resources", "arduino-cli.exe"))
    for c in cands:
        if c and os.path.isfile(c):
            return c
    sys.exit("arduino-cli not found. Pass --cli \"C:\\...\\arduino-cli.exe\" "
             "(Arduino IDE 2: <install folder>\\resources\\app\\lib\\backend\\resources\\arduino-cli.exe)")


def cli_base(cli):
    cfg = os.path.join(os.path.expanduser("~"), ".arduinoIDE", "arduino-cli.yaml")
    return [cli] + (["--config-file", cfg] if os.path.isfile(cfg) else [])


def find_header(base):
    dirs = []
    try:
        out = subprocess.run(base + ["config", "get", "directories.user"], capture_output=True, text=True).stdout.strip()
        if out:
            dirs.append(out)
    except Exception:
        pass
    home = os.path.expanduser("~")
    dirs += [os.path.join(home, "Documents", "Arduino")]
    dirs += glob.glob(os.path.join(home, "OneDrive*", "Documents", "Arduino"))
    dirs += glob.glob(os.path.join(home, "OneDrive*", "Dokumen", "Arduino"))
    for d in dirs:
        h = os.path.join(d, "libraries", "klasifikasi_kantuk2_inferencing", "src", "edge-impulse-sdk", "esp_nn_ablation.h")
        if os.path.isfile(h):
            return h
    sys.exit("esp_nn_ablation.h not found. Is V4_S3_ablasi.zip installed as a library?")


def run(cmd):
    print(">", " ".join(f'"{c}"' if " " in c else c for c in cmd), flush=True)
    r = subprocess.run(cmd)
    if r.returncode != 0:
        sys.exit(f"Command failed (exit {r.returncode}).")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--folder", required=True, help="folder with the 239 test images")
    ap.add_argument("--runs", nargs="+", default=["C1", "C2", "C3"])
    ap.add_argument("--cli")
    a = ap.parse_args()

    base = cli_base(find_cli(a.cli))
    header = find_header(base)
    sketch = os.path.join(HERE, "serial_classifier")
    # Short build path: the library has very deep file paths and Windows limits paths
    # to 260 characters, so a build folder inside OneDrive fails.
    build = os.environ.get("ABL_BUILD", r"C:\ab")
    os.makedirs(build, exist_ok=True)
    print("Header :", header)
    print("Sketch :", sketch)

    for name in a.runs:
        sw, out = RUNS[name]
        t0 = time.time()
        print(f"\n===== {name}: CONV,DW,ADD,SOFTMAX,FC,CHECK,FIX = {sw} -> {out} =====", flush=True)
        with open(header, "w") as f:
            f.write(HEADER.format(*sw))
        run(base + ["compile", "--clean", "--fqbn", FQBN, "--build-path", build, sketch])
        run(base + ["upload", "-p", a.port, "--fqbn", FQBN, "--input-dir", build, sketch])
        time.sleep(3)  # let the board boot
        cmd = [sys.executable, os.path.join(HERE, "send_images.py"), "--port", a.port,
               "--folder", a.folder, "--out", os.path.join(HERE, out)]
        if sw[5]:
            cmd += ["--report", os.path.join(HERE, out.replace(".csv", "_conv.txt"))]
        run(cmd)
        print(f"{name} done in {(time.time() - t0) / 60:.1f} min", flush=True)

    # leave the library with ESP-NN fully enabled, no check, edge fix on
    with open(header, "w") as f:
        f.write(HEADER.format(1, 1, 1, 1, 1, 0, 1))

    csvs = [os.path.join(HERE, RUNS[r][1]) for r in RUNS if os.path.isfile(os.path.join(HERE, RUNS[r][1]))]
    def find(f):  # next to the script, or in results/device of the repository
        for d in (HERE, os.path.join(HERE, "..", "results", "device")):
            if os.path.isfile(os.path.join(d, f)):
                return os.path.join(d, f)
        return None
    extra = [p for p in (find("V4_S3.csv"), find("V4.csv")) if p]
    ref = find("V2.csv")
    if not ref:
        sys.exit("V2.csv (reference run) not found; copy it next to this script.")
    print("\n===== Comparison with V2 (reference) =====", flush=True)
    run([sys.executable, os.path.join(HERE, "compare_variants.py")] + csvs + extra + ["--ref", ref])


if __name__ == "__main__":
    main()
