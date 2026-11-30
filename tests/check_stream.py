#!/usr/bin/env python3
"""Test suite for the G3910 macOS filters (runs on Linux or macOS).

Feeds synthetic CUPS raster jobs through rastertocanonijg3910 and maintenance
files through cmdtocanonijg3910, then checks the produced IVEC stream:

  * every command block is well-formed, namespaced XML, in the right order
  * SendData datasize equals the raster payload that follows it
  * every payload decodes with libcups' own PWG reader (tests/pwgdecode)
  * the page header matches what Canon's driver sends (sRGB 8-bit, 3 colours,
    printable-area geometry)
  * pixels: exact copy when the input already has the printable size; when
    scaling, each output pixel equals the input pixel at
    round_half_up(i * (src-1) / (dst-1)), the mapping Canon's stepping
    implements, with white margins around the centred image

Usage: check_stream.py BUILD_DIR PPD
"""
import os
import subprocess
import sys
import tempfile
import xml.dom.minidom
from fractions import Fraction

import numpy as np

BUILD, PPD = sys.argv[1], sys.argv[2]
FILTER = os.path.join(BUILD, "rastertocanonijg3910")
CMDFILTER = os.path.join(BUILD, "cmdtocanonijg3910")
GEN = os.path.join(BUILD, "gen_raster")
DEC = os.path.join(BUILD, "pwgdecode")
NS_IVEC = "http://www.canon.com/ns/cmd/2008/07/common/"
NS_VCN = "http://www.canon.com/ns/cmd/2008/07/canon/"
UUID = "6f1c2a9e-1b2c-4d5e-8f90-0123456789ab"

TMP = tempfile.mkdtemp(prefix="g3910test.")
failures = 0
checks = 0


def check(cond, msg):
    global failures, checks
    checks += 1
    if not cond:
        failures += 1
        print("    FAIL:", msg)
    return cond


# ------------------------------------------------------------------ parsing

def split_stream(data):
    """Returns [(operation, params dict, payload bytes|None, raw xml)]."""
    out, i = [], 0
    while i < len(data):
        if not data.startswith(b"<?xml", i):
            raise ValueError(f"expected <?xml at offset {i}, got {data[i:i+16]!r}")
        end = data.index(b"</cmd>", i) + len(b"</cmd>")
        raw = data[i:end]
        doc = xml.dom.minidom.parseString(raw)          # raises if malformed
        op = doc.getElementsByTagNameNS(NS_IVEC, "operation")[0].firstChild.data
        ps = doc.getElementsByTagNameNS(NS_IVEC, "param_set")[0]
        params = {"servicetype": ps.getAttribute("servicetype")}
        for n in ps.childNodes:
            if n.nodeType == n.ELEMENT_NODE:
                key = ("vcn:" if n.namespaceURI == NS_VCN else "") + n.localName
                params[key] = "".join(c.data for c in n.childNodes
                                      if c.nodeType in (c.TEXT_NODE, c.CDATA_SECTION_NODE))
        i = end
        payload = None
        if op == "SendData":
            size = int(params["datasize"])
            payload = data[i:i + size]
            i += size
        out.append((op, params, payload, raw))
    return out


def decode_pwg(payload):
    p = os.path.join(TMP, "page.pwg")
    ppm = os.path.join(TMP, "page.ppm")
    with open(p, "wb") as f:
        f.write(payload)
    r = subprocess.run([DEC, p, ppm], capture_output=True, text=True)
    hdr = dict(l.split("=", 1) for l in r.stdout.splitlines() if "=" in l)
    hdr["rc"] = r.returncode
    with open(ppm, "rb") as f:
        raw = f.read()
    # P6\nW H\n255\n
    parts = raw.split(b"\n", 3)
    w, h = map(int, parts[1].split())
    img = np.frombuffer(parts[3], dtype=np.uint8).reshape(h, w, 3)
    return hdr, img


# --------------------------------------------------------- expected pixels

def pattern(w, h, page, nc):
    x = np.arange(w, dtype=np.uint32)[None, :]
    y = np.arange(h, dtype=np.uint32)[:, None]
    band = (y // 97) % 4
    chans = []
    for c in range(3 if nc == 3 else 1):
        cc = c if nc == 3 else 1
        grad = (x + 31 * cc + 17 * page) & 0xff
        v = (x * np.uint32(2654435761)) ^ (y * np.uint32(40503)) ^ np.uint32((cc + 3 * page) * 977)
        v ^= v >> 13
        v = (v * np.uint32(0x5bd1e995)) & 0xffffffff
        v ^= v >> 15
        noise = v & 0xff
        flat = np.full_like(grad, 0 if cc == page % 3 else 200)
        val = np.where(band == 0, 255, np.where(band == 1, grad, np.where(band == 2, noise, flat)))
        chans.append(np.broadcast_to(val, (h, w)).astype(np.uint8))
    if nc == 1:
        return np.stack([chans[0]] * 3, axis=-1)
    return np.stack(chans, axis=-1)


def nn_index(src, dst):
    """Canon's integer stepping == round-half-up of i*(src-1)/(dst-1)."""
    if dst == 1:
        return np.zeros(1, dtype=np.int64)
    idx = [int(Fraction(i * (src - 1), dst - 1) + Fraction(1, 2)) for i in range(dst)]
    return np.array(idx, dtype=np.int64)


def destination(in_w, in_h, out_w, out_h):
    cw, ch = out_w / in_w, out_h / in_h
    if cw < ch:
        dw, dh = out_w, int(in_h * cw + 0.5)
        return dw, dh, 0, (out_h - dh) // 2
    dw, dh = int(in_w * ch + 0.5), out_h
    return dw, dh, (out_w - dw) // 2, 0


def expected_page(in_img, out_w, out_h):
    in_h, in_w = in_img.shape[:2]
    dw, dh, ox, oy = destination(in_w, in_h, out_w, out_h)
    out = np.full((out_h, out_w, 3), 255, dtype=np.uint8)
    rows, cols = nn_index(in_h, dh), nn_index(in_w, dw)
    out[oy:oy + dh, ox:ox + dw] = in_img[rows][:, cols]
    return out


# ----------------------------------------------------------------- running

def run_filter(w, h, pages, cs, size_name, pt, options, media="", ppd=PPD):
    ras = os.path.join(TMP, "in.ras")
    subprocess.run([GEN, ras, str(w), str(h), str(pages), cs, size_name,
                    str(pt[0]), str(pt[1]), media], check=True)
    env = dict(os.environ, TMPDIR=TMP)
    if ppd:
        env["PPD"] = ppd
    else:
        env.pop("PPD", None)
    opts = (options + f" job-uuid=urn:uuid:{UUID}").strip()
    with open(ras, "rb") as f:
        r = subprocess.run([FILTER, "42", "tester", "test job", "1", opts],
                           stdin=f, capture_output=True, env=env)
    return r.returncode, r.stdout, r.stderr.decode(errors="replace")


def check_job(name, blocks, n_pages, settings):
    ops = [b[0] for b in blocks]
    want = ["StartJob", "SetJobConfiguration", "SetConfiguration"] + \
           ["VendorCmd", "SendData"] * n_pages + ["EndJob"]
    check(ops == want, f"{name}: operation order {ops}")
    for op, p, _, raw in blocks:
        check(p.get("jobID") == "00000002", f"{name}: {op} jobID {p.get('jobID')}")
        check(p["servicetype"] == "print", f"{name}: {op} servicetype")
    sj = blocks[0][1]
    check(sj.get("bidi") == "0" and sj.get("vcn:forcepmdetection") == "OFF"
          and sj.get("vcn:host_environment") == "linux"
          and sj.get("job_description") == UUID, f"{name}: StartJob params {sj}")
    jc = blocks[1][1]
    check(jc.get("mismatch_mode") == "none" and len(jc.get("datetime", "")) == 14,
          f"{name}: SetJobConfiguration {jc}")
    sc = blocks[2][1]
    for k, v in settings.items():
        check(sc.get(k) == v, f"{name}: SetConfiguration {k}={sc.get(k)!r}, want {v!r}")
    nextpages = [p["vcn:nextpage"] for op, p, _, _ in blocks if op == "VendorCmd"]
    check(nextpages == ["ON"] * (n_pages - 1) + ["OFF"], f"{name}: nextpage {nextpages}")
    for op, p, payload, _ in blocks:
        if op == "SendData":
            check(p.get("format") == "PWGRaster", f"{name}: format")
            check(len(payload) == int(p["datasize"]), f"{name}: datasize vs payload")
            check(payload[:4] == b"RaS2", f"{name}: PWG sync word")


def run_case(name, w, h, pages, cs, size_name, pt, options, media, settings,
             printable, pixel_check=True, ppd=PPD, expect_warning=None):
    print(f"[{name}]")
    rc, out, err = run_filter(w, h, pages, cs, size_name, pt, options, media, ppd)
    if not check(rc == 0, f"{name}: exit code {rc}\n{err}"):
        return
    if expect_warning:
        check(expect_warning in err, f"{name}: expected warning '{expect_warning}'")
    blocks = split_stream(out)
    check_job(name, blocks, pages, settings)
    page_no = 0
    for op, p, payload, _ in blocks:
        if op != "SendData":
            continue
        hdr, img = decode_pwg(payload)
        check(hdr["rc"] == 0, f"{name}: libcups could not decode page {page_no}")
        check(hdr["MediaClass"] == "PwgRaster", f"{name}: MediaClass")
        check(hdr["cupsColorSpace"] == "19" and hdr["cupsNumColors"] == "3"
              and hdr["cupsBitsPerColor"] == "8" and hdr["cupsBitsPerPixel"] == "24"
              and hdr["cupsColorOrder"] == "0", f"{name}: colour format {hdr}")
        check((int(hdr["cupsWidth"]), int(hdr["cupsHeight"])) == printable,
              f"{name}: geometry {hdr['cupsWidth']}x{hdr['cupsHeight']} want {printable}")
        check(int(hdr["cupsBytesPerLine"]) == printable[0] * 3, f"{name}: bytes/line")
        check(hdr["HWResolution"] == "600,600", f"{name}: resolution")
        check(hdr["TotalPageCount"] == "1" and hdr["AlternatePrimary"] == str(0xffffff),
              f"{name}: Canon cupsInteger fields")
        if pixel_check:
            exp = expected_page(pattern(w, h, page_no, 1 if cs == "w" else 3), *printable)
            diff = int(np.count_nonzero(np.any(exp != img, axis=-1)))
            check(diff == 0, f"{name}: page {page_no}: {diff} pixels differ")
        page_no += 1
    print(f"    {len(blocks)} blocks, {page_no} page(s), {len(out)} bytes")


# ------------------------------------------------------------------- cases

A4 = (595, 842)
std = {"papersize": "iso_a4_210x297mm", "papertype": "stationery",
       "borderlessprint": "OFF", "printcolormode": "color", "duplexprint": "OFF"}

# 1. what macOS cgpdftoraster delivers: the imageable area -> exact copy
run_case("A4 imageable-area input, exact copy", 4800, 6826, 1, "srgb", "A4", A4,
         "PageSize=A4", "plain", std, (4800, 6826))
# 2. multi-page: nextpage ON/ON/OFF and one PWG stream per page
run_case("3-page job", 4800, 6826, 3, "srgb", "A4", A4, "PageSize=A4", "plain",
         std, (4800, 6826))
# 3. full-sheet input (what Ghostscript on Linux delivers) -> fitted like tocnpwg
run_case("A4 full-sheet input, scaled", 4961, 7016, 1, "rgb", "A4", A4,
         "PageSize=A4", "plain", std, (4800, 6826))
# 4. borderless on photo paper
run_case("A4 borderless glossy", 4958, 7017, 1, "srgb", "A4.bl", A4,
         "PageSize=A4.bl MediaType=glossygold", "glossygold",
         dict(std, papertype="custom-media-type-canon-3", borderlessprint="ON"),
         (5092, 7181))
# 5. borderless asked on plain paper -> printer would refuse; falls back
run_case("A4 borderless on plain falls back", 4958, 7017, 1, "srgb", "A4.bl", A4,
         "PageSize=A4.bl MediaType=plain", "plain", std, (4800, 6826),
         expect_warning="Borderless printing is not available")
# 6. monochrome selections
for opt in ("ColorModel=Gray", "CNGrayscale=True", "print-color-mode=monochrome"):
    run_case(f"monochrome via {opt}", 1200, 1700, 1, "srgb", "A4", A4,
             f"PageSize=A4 {opt}", "plain", dict(std, printcolormode="monochrome"),
             (4800, 6826))
# 7. grayscale (1-channel) input is expanded to sRGB
run_case("1-channel gray input", 800, 1137, 1, "w", "A4", A4, "PageSize=A4",
         "plain", std, (4800, 6826))
# 8. no PPD in the environment: settings from options / page header
run_case("no PPD, header fallback", 2239, 3411, 1, "srgb", "4x6", (288, 432),
         "MediaType=photopaper", "photopaper",
         dict(std, papersize="na_index-4x6_4x6in", papertype="photographic"),
         (2239, 3411), ppd=None)

# 9. every paper size and media type maps as Canon's driver maps it
SIZES = [("Letter", "na_letter_8.5x11in", (4800, 6411), (612, 792)),
         ("Letter.bl", "na_letter_8.5x11in", (5232, 6765), (612, 792)),
         ("legal", "na_legal_8.5x14in", (4800, 8211), (612, 1008)),
         ("A5", "iso_a5_148x210mm", (3335, 4771), (420, 595)),
         ("B5", "jis_b5_182x257mm", (4138, 5881), (516, 729)),
         ("5x7in.bl", "na_5x7_5x7in", (3132, 4365), (360, 504)),
         ("8x10", "custom_canon_203x254mm", (4639, 5811), (576, 720)),
         ("l.bl", "custom_canon_89x127mm", (2234, 3165), (252, 360)),
         ("Postcard", "jpn_hagaki_100x148mm", (2201, 3307), (283, 420)),
         ("envelop10p", "na_number-10_4.125x9.5in", (2314, 4825), (297, 684)),
         ("envelopdlp", "iso_dl_110x220mm", (2437, 4322), (312, 624)),
         ("businesscard.bl", "custom_canon_55x91mm", (1431, 2314), (156, 258)),
         ("square127.bl", "custom_canon_127x127mm", (3132, 3165), (360, 360))]
for kw, ivec, pa, pt in SIZES:
    media = "photopaper" if kw.endswith(".bl") else "plain"
    run_case(f"size {kw}", 300, 400, 1, "srgb", kw, pt,
             f"PageSize={kw} MediaType={media}", media,
             dict(std, papersize=ivec,
                  papertype="photographic" if media == "photopaper" else "stationery",
                  borderlessprint="ON" if kw.endswith(".bl") else "OFF"),
             pa, pixel_check=True)

MEDIA = {"plain": "stationery", "glossygold": "custom-media-type-canon-3",
         "luster": "custom-media-type-canon-17", "semigloss": "custom-media-type-canon-6",
         "glossypaper": "custom-media-type-canon-14", "matte": "custom-media-type-canon-15",
         "photopaper": "photographic", "envelope": "custom-media-type-canon-18",
         "ijpostcard": "custom-media-type-canon-11", "postcard": "custom-media-type-canon-12",
         "highres": "custom-media-type-canon-9"}
for kw, ivec in MEDIA.items():
    run_case(f"media {kw}", 200, 280, 1, "srgb", "A4", A4,
             f"PageSize=A4 MediaType={kw}", kw, dict(std, papertype=ivec),
             (4800, 6826), pixel_check=False)

# 10. robustness: unsupported input must not reach the printer half-sent
print("[empty input]")
r = subprocess.run([FILTER, "1", "u", "t", "1", ""], input=b"", capture_output=True,
                   env=dict(os.environ, PPD=PPD, TMPDIR=TMP))
check(r.returncode != 0 and r.stdout == b"", "empty input: no output, non-zero exit")

# 11. maintenance commands
print("[maintenance]")
CMDS = {"Clean all": ("Cleaning", {"type": "regular", "inkgroup": "all"}),
        "Clean": ("Cleaning", {"type": "regular", "inkgroup": "all"}),
        "PrintSelfTestPage": ("TestPrint", {"type": "nozzle_check"}),
        "com.canon.deepclean": ("Cleaning", {"type": "deep", "inkgroup": "all"}),
        "com.canon.clean-black": ("Cleaning", {"type": "regular", "inkgroup": "group1"}),
        "com.canon.clean-color": ("Cleaning", {"type": "regular", "inkgroup": "group2"}),
        "com.canon.deepclean-black": ("Cleaning", {"type": "deep", "inkgroup": "group1"})}
for cmd, (op, params) in CMDS.items():
    r = subprocess.run([CMDFILTER, "7", "u", "t", "1", f"job-uuid=urn:uuid:{UUID}"],
                       input=f"#CUPS-COMMAND\n{cmd}\n".encode(), capture_output=True,
                       env=dict(os.environ, PPD=PPD))
    if not check(r.returncode == 0, f"maintenance {cmd}: rc {r.returncode} {r.stderr!r}"):
        continue
    b = split_stream(r.stdout)
    check([x[0] for x in b] == ["StartJob", "SetJobConfiguration", op, "EndJob"],
          f"maintenance {cmd}: order {[x[0] for x in b]}")
    check(all(x[1]["servicetype"] == "maintenance" and x[1]["jobID"] == "00000002" for x in b),
          f"maintenance {cmd}: servicetype/jobID")
    check("vcn:forcepmdetection" not in b[0][1] and b[0][1]["vcn:host_environment"] == "linux",
          f"maintenance {cmd}: StartJob")
    for k, v in params.items():
        check(b[2][1].get(k) == v, f"maintenance {cmd}: {k}")
r = subprocess.run([CMDFILTER, "7", "u", "t", "1", ""],
                   input=b"#CUPS-COMMAND\nClean all\nSelfDestruct\n", capture_output=True)
check(r.returncode != 0 and r.stdout == b"",
      "maintenance: a bad line cancels the whole job before anything is sent")

# 12. hostile job title / uuid cannot inject XML
print("[injection]")
r = subprocess.run([CMDFILTER, "7", "u", "]]></x><y>", "1",
                    "job-uuid=urn:uuid:]]><evil/>"],
                   input=b"Clean all\n", capture_output=True)
b = split_stream(r.stdout)
check(b[0][1].get("job_description") == "", "uuid sanitised")

print(f"\n{checks - failures}/{checks} checks passed")
sys.exit(1 if failures else 0)
