# Opens the report in Word, fills in the table of contents and page numbers,
# saves it, and optionally exports a PDF. Usage:
#   powershell -File tools/update_report_toc.ps1 [pdf-path]
param([string]$Pdf = "")
$docx = Join-Path $PSScriptRoot "..\docs\report\Krait_Report.docx" | Resolve-Path
$word = New-Object -ComObject Word.Application
$word.Visible = $false
try {
    $doc = $word.Documents.Open($docx.Path)
    $doc.Fields.Update() | Out-Null
    foreach ($toc in $doc.TablesOfContents) { $toc.Update() }
    $doc.Save()
    if ($Pdf) { $doc.SaveAs2($Pdf, 17) }
    $doc.Close()
} finally {
    $word.Quit()
}
