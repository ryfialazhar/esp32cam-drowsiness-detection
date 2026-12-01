"""
Analysis of the live test recordings made on the web page (button "Unduh ZIP").

Combines one or more ZIP (or data.csv) files and reports:
  - frame level: accuracy, confusion matrix, precision / recall / F1 for "kantuk"
  - per subject, per lighting condition, per glasses, per brightness range
  - segment level: alarm raised in eyes-closed segments (and after how long),
    false alarms in eyes-open segments
Frames in the first second of each segment (transisi = 1) are left out, as on the page.

Usage:
    python analisis_uji_langsung.py uji_kantuk_*.zip
    python analisis_uji_langsung.py folder_with_zips --out hasil_uji --extract dataset
Options:
    --out DIR       write gabungan_data.csv, gabungan_segmen.csv and laporan.txt there
    --extract DIR   also copy all images to DIR/<label>/ (for uploading to Edge Impulse)
    --all           include the transition frames
"""
import argparse, csv, glob, io, os, statistics, sys, zipfile
from collections import defaultdict


def load(paths):
    rows, segs = [], []
    files = []
    for p in paths:
        if os.path.isdir(p):
            files += sorted(glob.glob(os.path.join(p, "*.zip")) + glob.glob(os.path.join(p, "*.csv")))
        elif glob.glob(p):
            files += sorted(glob.glob(p))
        else:
            print(f"Tidak ada file yang cocok dengan: {p}")
    if not files:
        sys.exit("Belum ada file ZIP hasil uji. Rekam dulu di halaman web (http://192.168.4.1), "
                 "tekan 'Unduh ZIP', lalu jalankan lagi dengan lokasi file ZIP-nya, misalnya:\n"
                 '  python analisis_uji_langsung.py "$HOME\\Downloads\\uji_kantuk_*.zip" --out hasil_uji')
    for i, f in enumerate(files):
        src = os.path.basename(f)
        if f.lower().endswith(".zip"):
            z = zipfile.ZipFile(f)
            r = list(csv.DictReader(io.TextIOWrapper(z.open("data.csv"), encoding="utf-8")))
            s = list(csv.DictReader(io.TextIOWrapper(z.open("segmen.csv"), encoding="utf-8"))) if "segmen.csv" in z.namelist() else []
        else:
            r = list(csv.DictReader(open(f, encoding="utf-8"))); s = []
        for x in r:
            x["sumber"] = src; x["seg_key"] = f"{i}:{x['segmen']}"
        for x in s:
            x["sumber"] = src; x["seg_key"] = f"{i}:{x['id']}"
        rows += r; segs += s
        print(f"{src}: {len(r)} frame, {len(s)} segmen")
    return files, rows, segs


def pct(a, b):
    return f"{100 * a / b:5.1f}%" if b else "    -"


def metrics(rows):
    c = defaultdict(int)
    for r in rows:
        c[(r["label_benar"], r["prediksi"])] += 1
    tp, fn, fp, tn = c[("kantuk", "kantuk")], c[("kantuk", "fokus")], c[("fokus", "kantuk")], c[("fokus", "fokus")]
    n = tp + fn + fp + tn
    prec = tp / (tp + fp) if tp + fp else 0
    rec = tp / (tp + fn) if tp + fn else 0
    f1 = 2 * prec * rec / (prec + rec) if prec + rec else 0
    return dict(n=n, acc=(tp + tn) / n if n else 0, tp=tp, fn=fn, fp=fp, tn=tn, prec=prec, rec=rec, f1=f1,
                acc_f=tn / (tn + fp) if tn + fp else 0, acc_k=rec)


def group_table(rows, key, title):
    g = defaultdict(list)
    for r in rows:
        g[key(r)].append(r)
    out = [f"\n{title}", f"{'grup':<28}{'frame':>7}{'akurasi':>10}{'terbuka':>10}{'tertutup':>10}{'ms':>7}"]
    for k in sorted(g):
        m = metrics(g[k])
        ms = statistics.mean(float(r["cls_ms"]) for r in g[k])
        out.append(f"{str(k):<28}{m['n']:>7}{pct(m['tn'] + m['tp'], m['n']):>10}"
                   f"{pct(m['tn'], m['tn'] + m['fp']):>10}{pct(m['tp'], m['tp'] + m['fn']):>10}{ms:>7.0f}")
    return out


def bright_bin(r):
    b = int(float(r["brightness"]))
    lo = b // 40 * 40
    return f"{lo:03d}-{lo + 39:03d}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("inputs", nargs="+")
    ap.add_argument("--out")
    ap.add_argument("--extract")
    ap.add_argument("--all", action="store_true")
    a = ap.parse_args()

    files, rows, segs = load(a.inputs)
    if not rows:
        sys.exit("No data found.")
    used = rows if a.all else [r for r in rows if r.get("transisi", "0") != "1"]

    m = metrics(used)
    rep = [f"Pengujian langsung ESP32-S3: {len(files)} file, {len(set(r['subjek'] for r in used))} subjek, "
           f"{len(used)} frame dinilai ({len(rows) - len(used)} frame transisi tidak dihitung)",
           f"\nTingkat frame",
           f"  akurasi               {pct(m['tp'] + m['tn'], m['n'])}",
           f"  benar saat terbuka    {pct(m['tn'], m['tn'] + m['fp'])}   (spesifisitas)",
           f"  benar saat tertutup   {pct(m['tp'], m['tp'] + m['fn'])}   (recall kantuk)",
           f"  presisi kantuk        {100 * m['prec']:5.1f}%",
           f"  F1 kantuk             {100 * m['f1']:5.1f}%",
           f"  waktu inferensi       {statistics.mean(float(r['cls_ms']) for r in used):.0f} ms rata-rata",
           f"\n  Matriks konfusi (baris = sebenarnya, kolom = prediksi)",
           f"                 fokus   kantuk",
           f"  fokus        {m['tn']:>7}  {m['fp']:>7}",
           f"  kantuk       {m['fn']:>7}  {m['tp']:>7}"]
    rep += group_table(used, lambda r: r["subjek"], "Per subjek")
    rep += group_table(used, lambda r: r["kondisi"], "Per kondisi cahaya")
    rep += group_table(used, lambda r: r["kacamata"], "Per kacamata")
    rep += group_table(used, bright_bin, "Per kecerahan rata-rata (0-255)")

    if segs:
        closed = [s for s in segs if s["label"] == "kantuk" and float(s["durasi_s"]) * 1000 > 2500]
        opened = [s for s in segs if s["label"] == "fokus"]
        hit = [s for s in closed if s["alarm"] == "1"]
        lat = [float(s["alarm_ms"]) / 1000 for s in hit if s["alarm_ms"]]
        fa = [s for s in opened if s["alarm"] == "1"]
        rep += ["\nTingkat segmen (alarm)",
                f"  segmen mata tertutup dengan alarm   {len(hit)}/{len(closed)} ({pct(len(hit), len(closed)).strip()})",
                f"  waktu sampai alarm                  "
                + (f"rata-rata {statistics.mean(lat):.2f} s, median {statistics.median(lat):.2f} s, maks {max(lat):.2f} s" if lat else "-"),
                f"  alarm palsu di segmen mata terbuka  {len(fa)}/{len(opened)} ({pct(len(fa), len(opened)).strip()})"]
    text = "\n".join(rep)
    print("\n" + text)

    if a.out:
        os.makedirs(a.out, exist_ok=True)
        cols = list(rows[0].keys())
        with open(os.path.join(a.out, "gabungan_data.csv"), "w", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, fieldnames=cols); w.writeheader(); w.writerows(rows)
        if segs:
            with open(os.path.join(a.out, "gabungan_segmen.csv"), "w", newline="", encoding="utf-8") as f:
                w = csv.DictWriter(f, fieldnames=list(segs[0].keys())); w.writeheader(); w.writerows(segs)
        with open(os.path.join(a.out, "laporan.txt"), "w", encoding="utf-8") as f:
            f.write(text + "\n")
        print(f"\nDisimpan di {a.out}")

    if a.extract:
        n = 0
        for f in files:
            if not f.lower().endswith(".zip"):
                continue
            z = zipfile.ZipFile(f)
            for name in z.namelist():
                if name.startswith("images/") and name.endswith(".jpg"):
                    label = name.split("/")[1]
                    d = os.path.join(a.extract, label); os.makedirs(d, exist_ok=True)
                    stem = os.path.splitext(os.path.basename(f))[0]   # avoids name clashes between sessions
                    with open(os.path.join(d, stem + "_" + os.path.basename(name)), "wb") as o:
                        o.write(z.read(name))
                    n += 1
        print(f"{n} gambar disalin ke {a.extract}/<label>/ (siap diunggah ke Edge Impulse)")


if __name__ == "__main__":
    main()
