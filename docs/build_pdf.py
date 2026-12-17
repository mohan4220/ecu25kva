#!/usr/bin/env python3
"""Build the whole project as PDFs -- one per document, plus one bible.

    .venv/bin/python docs/build_pdf.py

Everything lands in docs/pdf/. The per-document PDFs are for sending
someone a single memo; ECU-Bible.pdf is every document in reading order
behind a cover page, bookmarked so the PDF reader's outline pane works
as the table of contents.

How it works, and why this way:

  Markdown documents are converted to HTML here, then printed. The
  handbook pages are already HTML and are printed as they stand -- a
  temporary copy with print.css injected, never an edit to the source.
  So there is exactly one description of each document in the repo, and
  the PDF cannot drift from the page.

  Chrome is the renderer. It is the only engine on this machine that
  handles the handbook's inline SVG schematics, CSS custom properties
  and flex layout correctly; wkhtmltopdf's ancient WebKit does not, and
  neither pandoc nor LibreOffice sees the CSS at all.

  Chrome follows the viewer's colour scheme, and the handbook ships a
  dark theme. A PDF has no viewer preference, so each temporary copy
  stamps data-theme="light" on the root element before rendering -- the
  same attribute a reader's theme toggle would set.
"""
import base64
import functools
import html
import io
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

import markdown
from pypdf import PdfWriter

DOCS = pathlib.Path(__file__).resolve().parent
ROOT = DOCS.parent
OUT = DOCS / "pdf"
PRINT_CSS = (DOCS / "print.css").read_text()

CHROME = os.environ.get("CHROME") or shutil.which("google-chrome") \
    or shutil.which("chromium") \
    or shutil.which("chromium-browser") \
    or next((c for c in (r"C:\Program Files\Google\Chrome\Application\chrome.exe",
                         r"C:\Program Files (x86)\Google\Chrome\Application\chrome.exe")
             if os.path.exists(c)), None)

FONTS = (
    '<link rel="preconnect" href="https://fonts.googleapis.com">'
    '<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>'
    '<link rel="stylesheet" href="https://fonts.googleapis.com/css2?'
    'family=Archivo:wght@500;600;700&family=JetBrains+Mono:wght@400;500;700&'
    'family=Source+Serif+4:opsz,wght@8..60,400;8..60,600&display=swap">'
)

# Reading order. This is the order of the bible and of the cover's contents
# list: the two documents you read to understand the machine, then the spec
# that binds the design, then the research the spec rests on, then the plan.
#   (output stem, source path relative to docs/, title, one-line gloss)
BOOK = [
    ("00-status", "status.md", "Build Status",
     "What is done, what is not, and what each gap is waiting on"),
    ("00a-handoff", "HANDOFF.md", "Handoff",
     "Setting up on another machine, what is verified, what is open, the traps"),
    ("00b-sop", "SOP.md", "Standard Operating Procedure",
     "How to work: circuits, schematics and boards, the Simulink model, checks and release"),
    ("00c-simulink", "simulink-learning.md", "SOP: Learning the Simulink Model",
     "Eight lessons with exercises: the model, one signal end to end, the code, the proof, changing it"),
    ("00c2-inputs", "simulink-input-guide.md", "Simulink Model Guide: Each Input, Step by Step",
     "Why 27 models and one whole model; every input traced through each part, with its picture"),
    ("00c3-pid", "pid-tuning.md", "PID Tuning: The ECU's Control Loops, With an Example",
     "What each gain does, the governor tuned on the whole model, and the procedure on the engine"),
    ("00c4-equations", "equations.md", "Equations: The ECU in Mathematical Form",
     "Every equation the ECU computes, its plant, the board's scaling, the CAN scaling, the loops analysed"),
    ("00c5-mcu", "mcu-model-guide.md", "The STM32G474 in Simulink: A Model of the Chip",
     "The prototype's chip as Simulink blocks, generating its whole program; the points to note"),
    ("00c6-governor", "governor-model-guide.md", "The Speed Governor Model, ecu_gov: How It Works and How It Was Built",
     "One model taught in full: purpose, signal flow, every block, the arithmetic checked, simulation, C, tests"),
    ("00c7-mcu-design", "mcu-design-guide.md",
     "The ECU's Microcontroller Design: the STM32G474 Prototype, from Pin to Program",
     "Every pin, the circuits around the chip, the firmware, timing, faults, tests; what is verified and what is missing"),
    ("00d-step1", "work-step-1.md", "Work Step 1: How the ECU Works",
     "The model's flow, the circuit's flow, controller and plant, and every equation with its diagnosis"),
    ("01-handbook", "handbook/index.html", "Field Handbook",
     "The machine, its interface, the circuits in narrative, and how to run it"),
    ("02-sensors", "handbook/sensors.html", "Sensor Reference",
     "Every sensor: what it measures, how we read it, what we do with it"),
    ("03-circuits", "handbook/circuits.html", "Circuit Reference",
     "Every circuit block: schematic, reasoning, simulated result, limits"),
    ("04-spec", "superpowers/specs/2026-09-13-ecu-reconciled-spec-design.md",
     "Reconciled Specification",
     "Binding source of truth -- pin map, power, deviations, unknowns"),
    # The two documents the schematic is actually drawn from. Neither was
    # in the bible until 20 Sep 2026, which is how pinmap.md came to cite a
    # source file nobody had kept: a reference that is not bound is a
    # reference nobody re-reads.
    ("04a-pinmap", "pinmap.md", "MCU Pin Assignment",
     "S32K148 to the 94-way connector -- 37 signals, with package pins and reset state"),
    ("04b-bom", "bom_requirements.md", "BOM Requirements",
     "What the schematic has to buy, and the simulation block that says so"),
    ("04c-decisions", "decisions-log.md", "Design Decisions",
     "Every fork put to the owner: the question, the options, the choice, the reason"),
    ("04d-firmware", "firmware.md", "Firmware Guide",
     "How the engine-control software works: timing, safety, CAN, logs, knobs, tests, port"),
    ("04e-layout", "layout-guide.md", "PCB Layout Guide",
     "For the person routing the board: classes, the ground join, each block's critical loops"),
    ("04f-prototype", "../prototype/docs/bring-up.md", "Prototype Bring-up",
     "For the person at the bench: power the prototype up block by block, with expected readings"),
    ("04g-simulator", "../simulator/README.md", "Simulator Guide",
     "Run the firmware against the engine model in a browser, live or from scripts; Windows-ready"),
    ("05-engine", "research/01-engine-identity.md", "Memo 01 -- Engine Identity",
     "Which engine this actually is, established from five hardware constraints"),
    ("06-gcu", "research/02-kg640c-gcu.md", "Memo 02 -- KG640C Controller",
     "What the existing genset controller does, and what it needs from us"),
    ("07-connector", "research/03-ecu-connector.md", "Memo 03 -- ECU Connector",
     "The 94-pin connector: candidates, sourcing, and what stays unconfirmed"),
    ("08-injector", "research/04-injector-drive.md", "Memo 04 -- Injector Drive",
     "Bank sharing proved safe, and the drive envelope it has to hit"),
    ("09-mcu", "research/05-mcu-selection.md", "Memo 05 -- MCU Selection",
     "Why the S32K148, and the timing argument that actually binds"),
    ("10-standards", "research/06-standards.md", "Memo 06 -- Standards & Law",
     "ISO, CISPR and the CPCB IV+ certification position"),
    ("11-bom", "research/07-bom-sourcing.md", "Memo 07 -- BOM & Sourcing",
     "Costed bill of materials, India sourcing, single-source flags"),
    ("12-inspection", "research/08-engine-inspection-brief.md",
     "Memo 08 -- Engine Inspection Brief",
     "The measurements to take at the machine, grouped by machine state"),
    ("13-frontends", "research/09-resistive-sensor-frontends.md",
     "Memo 09 -- Resistive Sensor Front-Ends",
     "How DSE and SEDEMAC build temperature inputs, and what transfers"),
    ("15-turnoff", "research/10-injector-turnoff.md",
     "Memo 10 -- Injector Turn-Off",
     "What production drivers do with the coil energy, and the circuit to build"),
    ("16-supervisor", "research/11-supervisor-and-fail-safe-outputs.md",
     "Memo 11 -- Supervisor & Fail-Safe Outputs",
     "Watchdog, brownout, and what the outputs do while the MCU is in reset"),
    ("17-drivers", "research/12-driver-architecture.md",
     "Memo 12 -- Driver Architecture",
     "Integrated driver ICs versus discrete FETs, and why the rail decides it"),
    ("14-plan", "superpowers/plans/2026-09-13-phase1-research.md",
     "Phase 1 Research Plan",
     "The plan the eight memos were written against"),
]

# ---------------------------------------------------------------- markdown

MD_EXT = ["tables", "fenced_code", "sane_lists", "attr_list", "def_list",
          "toc", "md_in_html"]

# python-markdown has no task-list or strikethrough extension in core, and
# both appear throughout these documents: the inspection brief is a tick-box
# checklist, and the spec shows superseded reasoning struck through rather
# than deleting it.
TASK = re.compile(r"<li>\s*\[([ xX])\]\s*")
STRIKE = re.compile(r"~~(.+?)~~", re.S)

# GitHub (CommonMark) starts a list straight after a line of text, as in
# "**Found:**" followed by "- one"; python-markdown wants a blank line
# first and otherwise prints the items as running text in the paragraph.
# Give it the blank line. Only a bullet or a "1." at the margin starts a
# list here, as in CommonMark, and only when the block holds no list item
# yet (a second item, or one after a wrapped line of the first, is not a
# new list). Inside a block quote the same holds after the "> ". Code
# fences, the math ones too, are left alone.
LIST_START = re.compile(r"(?:[-*+]|1[.)])[ \t]")
QUOTED = re.compile(r"((?:>[ \t]?)*)(.*)")


def list_breaks(text):
    out, fence, in_list, prev = [], False, False, ("", "")
    for line in text.split("\n"):
        quote, rest = QUOTED.match(line).groups()
        if line.lstrip().startswith("```"):
            fence = not fence
        elif not fence:
            if not rest.strip():
                in_list = False
            elif LIST_START.match(rest):
                if not in_list and prev[1].strip() and prev[0].strip() == quote.strip():
                    out.append(quote.rstrip())
                in_list = True
        out.append(line)
        prev = (quote, rest)
    return "\n".join(out)


def md_to_body(text):
    """Markdown to an HTML fragment, with the two missing inline forms
    and lists started as GitHub starts them."""
    text = list_breaks(text)
    text = STRIKE.sub(lambda m: f"<del>{m.group(1)}</del>", text)
    text, drawn = math_out(text)
    body = markdown.markdown(text, extensions=MD_EXT)
    body = math_in(body, drawn)
    return TASK.sub(
        lambda m: '<li><input type="checkbox" disabled'
                  + (' checked' if m.group(1).lower() == "x" else '') + "> ",
        body)


# ---------------------------------------------------------------- math
#
# Equations are written in TeX the way GitHub shows them: a ```math block
# for a displayed equation, $`...`$ inside a sentence or a table cell.
# Chrome has no TeX, so each is drawn here by matplotlib's mathtext into an
# SVG and embedded as an image (vector in the PDF). A displayed
# \begin{aligned} ... \end{aligned} becomes a table of such images, one
# cell per & column, so its = signs line up as GitHub's do. mathtext knows
# most of TeX's math but not its environments, \bmod, \lvert or \land:
# an equation it cannot draw stops the build, naming it.

MATH_BLOCK = re.compile(r"^```math[ \t]*\n(.*?)\n```[ \t]*$", re.S | re.M)
MATH_INLINE = re.compile(r"\$`(.+?)`\$")
MATH_INK = "#171b1e"                 # print.css --ink
MATH_PT = {"display": 12.0, "text": 11.0, "table": 9.5}   # Computer Modern runs small


@functools.lru_cache(maxsize=None)
def math_img(tex, size):
    """One TeX expression as an <img>, its baseline on the text's."""
    import matplotlib
    matplotlib.use("svg")
    from matplotlib import mathtext
    from matplotlib.font_manager import FontProperties
    matplotlib.rcParams.update({"mathtext.fontset": "cm", "svg.fonttype": "path",
                                "svg.hashsalt": "ecu25kva", "savefig.transparent": True})
    buf = io.BytesIO()
    try:
        depth = mathtext.math_to_image(f"${tex}$", buf, prop=FontProperties(size=size),
                                       dpi=72, format="svg", color=MATH_INK)
    except ValueError as e:
        sys.exit(f"cannot draw the equation:\n  {tex}\n{e}")
    svg = buf.getvalue()
    w, h = (float(x) for x in re.search(rb'width="([\d.]+)pt" height="([\d.]+)pt"', svg).groups())
    return (f'<img class="m" alt="{html.escape(tex)}" style="width:{w:.2f}pt;height:{h:.2f}pt;'
            f'vertical-align:{-depth:.2f}pt" src="data:image/svg+xml;base64,'
            f'{base64.b64encode(svg).decode()}">')


def math_block(tex):
    """A displayed equation: one image, or an aligned table of them."""
    # mathtext sets every \frac in text style; a displayed one is full size
    tex = re.sub(r"\\frac(?=[{\s])", r"\\dfrac", tex.strip())
    m = re.fullmatch(r"\\begin\{aligned\}(.*)\\end\{aligned\}", tex, re.S)
    if not m:
        return f'<div class="eq">{math_img(" ".join(tex.split()), MATH_PT["display"])}</div>'
    rows = []
    for row in re.split(r"\\\\", m.group(1)):
        if not row.strip():
            continue
        cells = []
        for j, cell in enumerate(row.split("&")):
            cell = " ".join(cell.split())
            # columns alternate right, left as in TeX; a left cell that
            # starts with its relation keeps the relation's spacing
            side = "r" if j % 2 == 0 else "l"
            gap = " g" if j >= 2 and j % 2 == 0 else ""
            img = math_img(("{}" + cell) if side == "l" else cell, MATH_PT["display"]) if cell else ""
            cells.append(f'<td class="{side}{gap}">{img}</td>')
        rows.append("<tr>" + "".join(cells) + "</tr>")
    return f'<table class="eqa">{"".join(rows)}</table>'


def math_out(text):
    """Swap every equation for a token Markdown leaves alone."""
    drawn = []

    def keep(html_):
        drawn.append(html_)
        return f"MATHQ{len(drawn) - 1}QMATH"

    text = MATH_BLOCK.sub(lambda m: "\n" + keep(math_block(m.group(1))) + "\n", text)
    lines = text.split("\n")
    for i, line in enumerate(lines):
        size = MATH_PT["table"] if line.lstrip().startswith("|") else MATH_PT["text"]
        lines[i] = MATH_INLINE.sub(lambda m: keep(math_img(m.group(1).strip(), size)), line)
    return "\n".join(lines), drawn


def math_in(body, drawn):
    """Put the drawn equations where their tokens landed."""
    body = re.sub(r"<p>MATHQ(\d+)QMATH</p>", lambda m: drawn[int(m.group(1))], body)
    return re.sub(r"MATHQ(\d+)QMATH", lambda m: drawn[int(m.group(1))], body)


IMG_SRC = re.compile(r'(<img\b[^>]*?\bsrc=")([^"]+)(")')


def md_page(src, title):
    """A full printable page built around one Markdown document."""
    body = md_to_body(src.read_text())
    # An image is written relative to its document, but the page is printed
    # from a temporary folder: point it at the file itself.
    body = IMG_SRC.sub(
        lambda m: m.group(1) + (m.group(2) if re.match(r"[a-z]+:", m.group(2))
                                else (src.parent / m.group(2)).resolve().as_uri()) + m.group(3),
        body)
    # The document's own <h1> is its title; the eyebrow above it says where
    # the file lives, so a printed page can be traced back to the repo.
    rel = src.relative_to(ROOT)
    return (f"<title>{html.escape(title)}</title>{FONTS}"
            f"<style>{PRINT_CSS}</style>"
            f'<article class="doc"><p class="docmeta">{html.escape(str(rel))}</p>'
            f"{body}</article>")


# ---------------------------------------------------------------- html prep

def html_page(src):
    """An existing handbook page, with print rules and a forced light theme.

    The source file is never modified. print.css is appended after the
    page's own <style>, so its @media print block wins on specificity ties,
    and the theme stamp runs before first paint.
    """
    return (src.read_text()
            + f"<style>{PRINT_CSS}</style>"
            + '<script>document.documentElement.dataset.theme="light"</script>')


# ---------------------------------------------------------------- cover

def cover_page():
    items = "".join(
        f"<li><b>{html.escape(t)}</b><br><span style='color:var(--ink-3)'>"
        f"{html.escape(g)}</span></li>"
        for _, _, t, g in BOOK)
    return f"""<title>Genset ECU -- Complete Documentation</title>{FONTS}
<style>{PRINT_CSS}</style>
<article class="doc cover">
  <div class="top">
    <p class="eyebrow">Kirloskar 3GK550ETA 4SR1 &middot; GK3.8703 &middot; 25 kVA</p>
    <h1>Replacement Engine Control Unit</h1>
    <p class="sub">Complete documentation: the machine, the circuits, the
      specification, and the research all of it rests on.</p>
  </div>
  <div class="mid">
    <p>This replaces the <b>Engine Control Unit</b> block on page 1 of the
      Kirloskar troubleshooting wiring diagram, manual 08-GP3-60-001. Every
      pin, signal and colour in these pages was read out of that document
      or measured in simulation; where something is inferred rather than
      confirmed, it says so on the line.</p>
    <p>The engine has not been inspected yet. Of twelve items on the unknowns
      register, two are answered by inference and none is confirmed &mdash;
      every confirmation needs the machine. The CPCB IV+ certification
      position in Memo 06 is a decision for the machine's owners, not an
      engineering
      conclusion. <b>Read that memo before fitting anything.</b></p>
  </div>
  <div class="contents">
    <h2>Contents</h2>
    <ol>{items}</ol>
  </div>
  <div class="foot">
    <span>Genset ECU project</span>
    <span>{len(BOOK)} documents</span>
  </div>
</article>"""


# ---------------------------------------------------------------- render

def render(source_html, pdf_path, workdir):
    """Print one HTML string to PDF with headless Chrome."""
    page = workdir / (pdf_path.stem + ".html")
    page.write_text(source_html, encoding="utf-8")
    cmd = [
        CHROME, "--headless", "--disable-gpu", "--no-sandbox",
        "--no-pdf-header-footer",
        "--run-all-compositor-stages-before-draw",
        # Web fonts are fetched over the network. Virtual time lets the
        # page finish loading them before the snapshot, instead of
        # printing the fallback stack and racing the request.
        "--virtual-time-budget=12000",
        f"--print-to-pdf={pdf_path}",
        page.as_uri(),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=180)
    if not pdf_path.exists():
        sys.exit(f"chrome failed on {pdf_path.name}:\n{r.stderr[-2000:]}")


def main():
    if CHROME is None:
        sys.exit("no Chrome/Chromium found -- it is the renderer")
    OUT.mkdir(exist_ok=True)
    work = pathlib.Path(tempfile.mkdtemp(prefix="ecu-pdf-"))
    built = []

    cover = OUT / "00-cover.pdf"
    render(cover_page(), cover, work)
    print(f"  {'00-cover':<16} cover")

    for stem, rel, title, _ in BOOK:
        src = DOCS / rel
        if not src.exists():
            sys.exit(f"missing source: {src}")
        page = html_page(src) if src.suffix == ".html" else md_page(src, title)
        pdf = OUT / f"{stem}.pdf"
        render(page, pdf, work)
        built.append((pdf, title))
        print(f"  {stem:<16} {title}")

    # One file, bookmarked. append()'s outline_item makes each document a
    # top-level entry in the reader's outline pane -- which is the table of
    # contents that actually gets used, the printed one on the cover being
    # for the paper copy.
    bible = OUT / "ECU-Bible.pdf"
    w = PdfWriter()
    w.append(cover)
    for pdf, title in built:
        w.append(str(pdf), outline_item=title)
    w.write(bible)
    w.close()

    shutil.rmtree(work, ignore_errors=True)
    pages = len(__import__("pypdf").PdfReader(bible).pages)
    print(f"\n{len(built)} documents -> {OUT}")
    print(f"ECU-Bible.pdf  {pages} pages")


if __name__ == "__main__":
    main()
