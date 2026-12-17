// Builds docs/report/Krait_Report.docx from docs/report/REPORT.md.
// Usage: node tools/make_report_docx.js
// Black and white only: Times New Roman for text, Consolas for code.
const fs = require("fs");
const path = require("path");
const {
  Document, Packer, Paragraph, TextRun, ImageRun, Table, TableRow, TableCell,
  HeadingLevel, AlignmentType, BorderStyle, WidthType, TableOfContents,
  Footer, Header, PageNumber, PageBreak, LevelFormat, VerticalAlign,
} = require("docx");

const ROOT = path.resolve(__dirname, "..");
const REPORT_DIR = path.join(ROOT, "docs", "report");
const SRC = path.join(REPORT_DIR, "REPORT.md");
const OUT = path.join(REPORT_DIR, "Krait_Report.docx");

const FONT = "Times New Roman";
const MONO = "Consolas";
const BLACK = "000000";
const PAGE_W = 11906, PAGE_H = 16838, MARGIN = 1440; // A4, 1 inch margins
const TEXT_W = PAGE_W - 2 * MARGIN;                  // 9026 DXA

// ---------- inline text: **bold**, *italic*, `code`, [text](link) ----------
function inline(text, base = {}) {
  const runs = [];
  const re = /(\*\*(.+?)\*\*|`([^`]+)`|\[([^\]]+)\]\([^)]+\)|\*(.+?)\*)/g;
  let last = 0, m;
  while ((m = re.exec(text)) !== null) {
    if (m.index > last) runs.push(new TextRun({ text: text.slice(last, m.index), ...base }));
    if (m[2] !== undefined) runs.push(...inline(m[2], { ...base, bold: true }));
    else if (m[3] !== undefined) runs.push(new TextRun({ text: m[3], ...base, font: MONO, size: base.size ? base.size - 2 : 21 }));
    else if (m[4] !== undefined) runs.push(...inline(m[4], base));
    else if (m[5] !== undefined) runs.push(...inline(m[5], { ...base, italics: true }));
    last = re.lastIndex;
  }
  if (last < text.length) runs.push(new TextRun({ text: text.slice(last), ...base }));
  return runs;
}

// ---------- blocks ----------
const thin = { style: BorderStyle.SINGLE, size: 4, color: BLACK };
const box = { top: thin, bottom: thin, left: thin, right: thin };

function caption(text, before = 120, after = 80) {
  return new Paragraph({
    alignment: AlignmentType.CENTER,
    keepNext: true,
    spacing: { before, after },
    children: inline(text, { italics: true, size: 21 }),
  });
}

function codeBlock(lines) {
  return lines.map((line, i) => new Paragraph({
    border: { ...box, top: { ...thin, space: 4 }, bottom: { ...thin, space: 4 }, left: { ...thin, space: 6 }, right: { ...thin, space: 6 } },
    spacing: { before: 0, after: i === lines.length - 1 ? 200 : 0, line: 240 },
    keepLines: true,
    keepNext: i < lines.length - 1 && lines.length <= 45,
    indent: { left: 120, right: 120 },
    children: [new TextRun({ text: line.length ? line : " ", font: MONO, size: 17 })],
  }));
}

function plainLen(s) { return s.replace(/\*\*|`|\[|\]\([^)]+\)/g, "").length; }

function table(rows) {
  const n = rows[0].length;
  // column widths in proportion to the longest cell, each at least 12%
  const longest = Array.from({ length: n }, (_, c) =>
    Math.max(...rows.map(r => Math.min(plainLen(r[c] || ""), 60)), 4));
  const total = longest.reduce((a, b) => a + b, 0);
  let widths = longest.map(l => Math.max(Math.round(TEXT_W * l / total), Math.round(TEXT_W * 0.12)));
  const scale = TEXT_W / widths.reduce((a, b) => a + b, 0);
  widths = widths.map(w => Math.floor(w * scale));
  widths[n - 1] += TEXT_W - widths.reduce((a, b) => a + b, 0);

  return new Table({
    width: { size: TEXT_W, type: WidthType.DXA },
    columnWidths: widths,
    borders: { ...box, insideHorizontal: thin, insideVertical: thin },
    rows: rows.map((r, ri) => new TableRow({
      tableHeader: ri === 0,
      cantSplit: true,
      children: r.map((cell, ci) => new TableCell({
        width: { size: widths[ci], type: WidthType.DXA },
        borders: box,
        verticalAlign: VerticalAlign.CENTER,
        margins: { top: 60, bottom: 60, left: 100, right: 100 },
        children: [new Paragraph({
          spacing: { before: 0, after: 0 },
          children: inline(cell, { size: 21, bold: ri === 0 }),
        })],
      })),
    })),
  });
}

function image(file, cap) {
  const data = fs.readFileSync(path.join(REPORT_DIR, file));
  const w = data.readUInt32BE(16), h = data.readUInt32BE(20); // PNG header
  const width = 560;
  return [
    new Paragraph({
      alignment: AlignmentType.CENTER, keepNext: true, spacing: { before: 120, after: 0 },
      children: [new ImageRun({ type: "png", data, transformation: { width, height: Math.round(width * h / w) },
        altText: { title: cap, description: cap, name: cap } })],
    }),
    caption(cap, 80, 200),
  ];
}

// ---------- markdown to docx blocks ----------
function convert(md) {
  const lines = md.replace(/\r/g, "").split("\n");
  const out = [];
  let i = 0;
  // skip the title and the note about the files, up to the first section
  while (i < lines.length && !lines[i].startsWith("## ")) i++;

  const heads = { "## ": HeadingLevel.HEADING_1, "### ": HeadingLevel.HEADING_2, "#### ": HeadingLevel.HEADING_3 };
  let firstH1 = true;
  while (i < lines.length) {
    const line = lines[i];
    if (line.trim() === "") { i++; continue; }

    const h = Object.keys(heads).find(k => line.startsWith(k));
    if (h) {
      const level = heads[h];
      if (level === HeadingLevel.HEADING_1 && !firstH1) out.push(new Paragraph({ children: [new PageBreak()] }));
      if (level === HeadingLevel.HEADING_1) firstH1 = false;
      out.push(new Paragraph({ heading: level, children: inline(line.slice(h.length)) }));
      i++; continue;
    }
    if (line.startsWith("```")) {
      const body = [];
      i++;
      while (i < lines.length && !lines[i].startsWith("```")) body.push(lines[i++]);
      i++;
      out.push(...codeBlock(body));
      continue;
    }
    const img = line.match(/^!\[(.+)\]\((.+)\)$/);
    if (img) { out.push(...image(img[2], img[1])); i++; continue; }
    if (/^\*[^*].*\*$/.test(line.trim())) { out.push(caption(line.trim().slice(1, -1))); i++; continue; }
    if (line.startsWith("|")) {
      const rows = [];
      while (i < lines.length && lines[i].startsWith("|")) {
        const cells = lines[i].trim().replace(/^\||\|$/g, "").split(/(?<!\\)\|/).map(s => s.trim());
        if (!cells.every(c => /^:?-+:?$/.test(c))) rows.push(cells);
        i++;
      }
      out.push(table(rows));
      out.push(new Paragraph({ spacing: { before: 0, after: 120 }, children: [] }));
      continue;
    }
    const bullet = line.match(/^- (.*)$/), num = line.match(/^(\d+)\. (.*)$/);
    if (bullet || num) {
      let text = bullet ? bullet[1] : num[2];
      i++;
      while (i < lines.length && /^ {2,}\S/.test(lines[i])) text += " " + lines[i++].trim();
      out.push(new Paragraph({
        numbering: { reference: bullet ? "bullets" : "steps", level: 0 },
        spacing: { before: 0, after: 80 },
        children: inline(text),
      }));
      continue;
    }
    // paragraph: join lines until a blank line or another block
    let text = line.trim();
    i++;
    while (i < lines.length && lines[i].trim() !== "" && !/^(#|```|\||- |\d+\. |!\[|\*[^*])/.test(lines[i])) text += " " + lines[i++].trim();
    out.push(new Paragraph({ alignment: AlignmentType.JUSTIFIED, children: inline(text) }));
  }
  return out;
}

// ---------- cover page, modelled on the GIKI assignment cover ----------
function cover() {
  const logo = fs.readFileSync(path.join(REPORT_DIR, "images", "giki_logo.png"));
  const center = (children, spacing = {}) => new Paragraph({ alignment: AlignmentType.CENTER, spacing: { before: 0, after: 0, ...spacing }, children });
  const t = (text, opts = {}) => new TextRun({ text, font: FONT, ...opts });
  return [
    center([t("TERM PROJECT REPORT", { size: 44 })], { before: 600, after: 120 }),
    center([t("Krait: A Compiler for a Typed Subset of Python", { size: 26, italics: true })], { after: 360 }),
    center([t("By:", { size: 22 })], { after: 200 }),
    center([t("YAWAR KAMAL (2023763)", { size: 26, bold: true })], { after: 60 }),
    center([t("MUAZ NADEEM (2023322)", { size: 26, bold: true })], { after: 60 }),
    center([t("MUHAMMAD BILAL (2023394)", { size: 26, bold: true })], { after: 480 }),
    center([new ImageRun({ type: "png", data: logo, transformation: { width: 190, height: 192 },
      altText: { title: "GIKI logo", description: "Logo of the Ghulam Ishaq Khan Institute", name: "logo" } })], { after: 480 }),
    center([t("Submitted to:", { size: 26, bold: true })]),
    center([t("Sir Waheed Ahmed", { size: 26 })]),
    center([t("(Course Instructor)", { size: 26 })], { after: 280 }),
    center([t("Course:", { size: 26, bold: true })]),
    center([t("Compiler Construction (CS424)", { size: 26 })], { after: 2700 }),
    new Paragraph({ border: { bottom: { style: BorderStyle.SINGLE, size: 8, color: BLACK, space: 1 } }, spacing: { before: 0, after: 160 }, children: [] }),
    center([t("GHULAM ISHAQ KHAN INSTITUTE", { size: 28, bold: true })]),
    center([t("OF ENGINEERING SCIENCES AND", { size: 28, bold: true })]),
    center([t("TECHNOLOGY SWABI, TOPI", { size: 28, bold: true })]),
  ];
}

function tocPage() {
  return [
    new Paragraph({ alignment: AlignmentType.CENTER, spacing: { before: 0, after: 360 },
      children: [new TextRun({ text: "Table of Contents", font: FONT, size: 32, bold: true })] }),
    new TableOfContents("Table of Contents", { hyperlink: true, headingStyleRange: "1-2" }),
  ];
}

// ---------- document ----------
const heading = (size, before, after) => ({
  run: { font: FONT, size, bold: true, color: BLACK },
  paragraph: { spacing: { before, after }, keepNext: true, keepLines: true },
});

const doc = new Document({
  creator: "Yawar Kamal, Muaz Nadeem, Muhammad Bilal",
  title: "Krait: Final Report",
  description: "CS424 Compiler Construction term project report",
  features: { updateFields: true },
  styles: {
    default: { document: { run: { font: FONT, size: 24, color: BLACK }, paragraph: { spacing: { after: 140, line: 276 } } } },
    paragraphStyles: [
      { id: "Heading1", name: "Heading 1", basedOn: "Normal", next: "Normal", quickFormat: true, ...heading(32, 0, 240), paragraph: { ...heading(32, 0, 240).paragraph, outlineLevel: 0 } },
      { id: "Heading2", name: "Heading 2", basedOn: "Normal", next: "Normal", quickFormat: true, ...heading(26, 280, 140), paragraph: { ...heading(26, 280, 140).paragraph, outlineLevel: 1 } },
      { id: "Heading3", name: "Heading 3", basedOn: "Normal", next: "Normal", quickFormat: true, ...heading(24, 200, 100), paragraph: { ...heading(24, 200, 100).paragraph, outlineLevel: 2 } },
    ],
  },
  numbering: {
    config: [
      { reference: "bullets", levels: [{ level: 0, format: LevelFormat.BULLET, text: "•", alignment: AlignmentType.LEFT,
        style: { paragraph: { indent: { left: 720, hanging: 360 } } } }] },
      { reference: "steps", levels: [{ level: 0, format: LevelFormat.DECIMAL, text: "%1.", alignment: AlignmentType.LEFT,
        style: { paragraph: { indent: { left: 720, hanging: 360 } } } }] },
    ],
  },
  sections: [
    { properties: { page: { size: { width: PAGE_W, height: PAGE_H }, margin: { top: MARGIN, bottom: MARGIN, left: MARGIN, right: MARGIN } } },
      children: cover() },
    { properties: { page: { size: { width: PAGE_W, height: PAGE_H }, margin: { top: MARGIN, bottom: MARGIN, left: MARGIN, right: MARGIN } } },
      children: tocPage() },
    {
      properties: { page: { size: { width: PAGE_W, height: PAGE_H }, margin: { top: MARGIN, bottom: MARGIN, left: MARGIN, right: MARGIN },
        pageNumbers: { start: 1 } } },
      headers: { default: new Header({ children: [new Paragraph({
        alignment: AlignmentType.RIGHT,
        border: { bottom: { style: BorderStyle.SINGLE, size: 4, color: BLACK, space: 4 } },
        children: [new TextRun({ text: "Krait: Compiler Construction (CS424) Term Project", italics: true, size: 18 })] })] }) },
      footers: { default: new Footer({ children: [new Paragraph({ alignment: AlignmentType.CENTER,
        children: [new TextRun({ children: [PageNumber.CURRENT], size: 20 })] })] }) },
      children: convert(fs.readFileSync(SRC, "utf8")),
    },
  ],
});

Packer.toBuffer(doc).then(buf => { fs.writeFileSync(OUT, buf); console.log("wrote " + OUT); });
