# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Quill round 4: Word test files. Drives Microsoft Word on Windows (COM) to
# write a set of .docx files into generated/quill-docx, each with a PDF of
# how Word lays it out. With -Check, opens the .docx files Quill wrote
# (generated/quill-docx/up/*.docx) in Word and writes a PDF of each, so a
# file Word cannot open shows up as an error.
#
# Built-in styles are chosen by Word's constants, not by name, so the script
# works in a Word of any language.

param(
	[string]$OutDir = (Join-Path $PSScriptRoot "..\generated\quill-docx"),
	[string]$Picture = (Join-Path $PSScriptRoot `
		"..\distro\artwork\boot_splash\icons-src\png\1.png"),
	[switch]$Check,
	# Opens every .odt in -OutDir (a ZIP-flag probe). Not a sample.
	[switch]$ZipProbe
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$Picture = (Resolve-Path $Picture).Path

$word = New-Object -ComObject Word.Application
$word.Visible = $false
$word.DisplayAlerts = 0

function Save-Document($document, [string]$name) {
	[string]$path = Join-Path $OutDir $name
	$document.SaveAs2($path, 16)
	$pdf = [IO.Path]::ChangeExtension($path, ".pdf")
	$document.ExportAsFixedFormat($pdf, 17)
	$document.Close([ref]0)
	Write-Output "wrote $path"
}

# A built-in document property; PowerShell cannot reach them directly.
function Set-Property($document, [string]$name, [string]$value) {
	$properties = $document.BuiltInDocumentProperties
	$property = [System.__ComObject].InvokeMember("Item", "GetProperty",
		$null, $properties, @($name))
	[System.__ComObject].InvokeMember("Value", "SetProperty", $null,
		$property, @($value)) | Out-Null
}

# Types `text` and keeps its range; Set-Formats gives each range its look
# afterwards. Formatting as it is typed would carry on into the next text.
$script:pending = @()
function Add-Run($document, [string]$text, [scriptblock]$format) {
	$selection = $word.Selection
	$start = $selection.Start
	$selection.TypeText($text)
	if ($format -ne $null) {
		$script:pending += ,@($start, $selection.Start, $format)
	}
}

function Set-Formats($document) {
	foreach ($item in $script:pending) {
		& $item[2] $document.Range($item[0], $item[1])
	}
	$script:pending = @()
}

try {
	if ($ZipProbe) {
		$files = Get-ChildItem $OutDir -Filter *.odt
		foreach ($file in $files) {
			try {
				$document = $word.Documents.Open($file.FullName, $false, $true,
					$false)
				$pages = $document.ComputeStatistics(2)
				$document.Close([ref]0)
				Write-Output "ok $($file.Name): $pages pages"
			} catch {
				Write-Output "FAILED $($file.Name): $($_.Exception.Message)"
			}
		}
		return
	}

	if ($Check) {
		$files = Get-ChildItem (Join-Path $OutDir "up") -Filter *.docx
		foreach ($file in $files) {
			try {
				$document = $word.Documents.Open($file.FullName, $false, $true,
					$false)
				$pdf = [IO.Path]::ChangeExtension($file.FullName, ".pdf")
				$document.ExportAsFixedFormat($pdf, 17)
				$pages = $document.ComputeStatistics(2)
				# Round 6: what Word sees of the changes and comments.
				$revisions = $document.Revisions.Count
				$comments = $document.Comments.Count
				$resolved = 0
				foreach ($comment in $document.Comments) {
					if ($comment.Done) { $resolved++ }
				}
				$document.Close([ref]0)
				Write-Output ("ok $($file.Name): $pages pages, $revisions " +
					"changes, $comments comments ($resolved resolved)")
			} catch {
				Write-Output "FAILED $($file.Name): $($_.Exception.Message)"
			}
		}
		return
	}

	# 1. Text: character and paragraph properties, tabs, breaks, the
	# title and author.
	$d = $word.Documents.Add()
	Set-Property $d "Title" "Quill text test"
	Set-Property $d "Author" "R5 Tester"
	$s = $word.Selection
	Add-Run $d "Plain text, " $null
	Add-Run $d "bold" { param($r) $r.Font.Bold = 1 }
	Add-Run $d ", " $null
	Add-Run $d "italic" { param($r) $r.Font.Italic = 1 }
	Add-Run $d ", " $null
	Add-Run $d "underlined" { param($r) $r.Font.Underline = 1 }
	Add-Run $d ", " $null
	Add-Run $d "struck out" { param($r) $r.Font.StrikeThrough = 1 }
	Add-Run $d ", " $null
	Add-Run $d "red" { param($r) $r.Font.Color = 255 }
	Add-Run $d ", " $null
	Add-Run $d "highlighted" { param($r) $r.HighlightColorIndex = 7 }
	Add-Run $d ", " $null
	Add-Run $d "18 point" { param($r) $r.Font.Size = 18 }
	Add-Run $d " and " $null
	Add-Run $d "Courier New" { param($r) $r.Font.Name = "Courier New" }
	Add-Run $d "." $null
	Set-Formats $d
	$s.TypeParagraph()
	$s.ParagraphFormat.Alignment = 1
	$s.TypeText("Centred.")
	$s.TypeParagraph()
	$s.ParagraphFormat.Alignment = 2
	$s.TypeText("Right.")
	$s.TypeParagraph()
	$s.ParagraphFormat.Alignment = 3
	$s.TypeText("Justified text that runs over more than one line, so the " +
		"spacing between the words can be seen to stretch. It goes on a " +
		"little longer to be sure of it.")
	$s.TypeParagraph()
	$s.ParagraphFormat.Alignment = 0
	$s.ParagraphFormat.LeftIndent = 36
	$s.ParagraphFormat.FirstLineIndent = 18
	$s.ParagraphFormat.SpaceBefore = 12
	$s.ParagraphFormat.SpaceAfter = 12
	$s.ParagraphFormat.LineSpacingRule = 1
	$s.TypeText("Indented 36 points, first line 18 more, 12 points before " +
		"and after, one and a half lines apart. Long enough to wrap onto a " +
		"second line.")
	$s.TypeParagraph()
	$s.ParagraphFormat.Reset()
	$s.ParagraphFormat.TabStops.Add(144, 1) | Out-Null
	$s.ParagraphFormat.TabStops.Add(288, 2) | Out-Null
	$s.TypeText("Tab:`tcentre`tright")
	$s.TypeParagraph()
	$s.ParagraphFormat.TabStops.ClearAll()
	$s.TypeText("Before a line break")
	$s.InsertBreak(6)
	$s.TypeText("after it.")
	$s.TypeParagraph()
	$s.InsertBreak(7)
	$s.TypeText("On page 2.")
	Save-Document $d "word-text.docx"

	# 2. Styles, lists, header and footer with page numbers.
	$d = $word.Documents.Add()
	$s = $word.Selection
	$s.Style = $d.Styles.Item(-63)	# Title
	$s.TypeText("Styles and lists")
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-2)	# Heading 1
	$s.TypeText("Heading one")
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-1)	# Normal
	$s.TypeText("Body text under the heading.")
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-3)	# Heading 2
	$s.TypeText("Heading two")
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-181)	# Quote
	$s.TypeText("A quote in the Quote style.")
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-1)
	$s.Range.ListFormat.ApplyBulletDefault()
	$s.TypeText("First bullet")
	$s.TypeParagraph()
	$s.TypeText("Second bullet")
	$s.TypeParagraph()
	$s.Range.ListFormat.RemoveNumbers()
	$s.TypeText("Between the lists.")
	$s.TypeParagraph()
	# An outline list: the default number list has one level only.
	$outline = $word.ListGalleries.Item(3).ListTemplates.Item(1)
	$s.Range.ListFormat.ApplyListTemplate($outline)
	$s.TypeText("First number")
	$s.TypeParagraph()
	$s.TypeText("Second number")
	$s.TypeParagraph()
	$s.Range.ListFormat.ListIndent()
	$s.TypeText("Number one level down")
	$s.TypeParagraph()
	$s.Range.ListFormat.ListOutdent()
	$s.TypeText("Third number")
	$s.TypeParagraph()
	$s.Range.ListFormat.RemoveNumbers()
	$s.TypeText("After the list.")
	$section = $d.Sections.Item(1)
	$section.Headers.Item(1).Range.Text = "Header of the styles test"
	$footer = $section.Footers.Item(1)
	$footer.Range.Text = "Page  of "
	# A range of the footer itself; the later field goes in first.
	$start = $footer.Range.Start
	$place = $footer.Range
	$place.SetRange($start + 9, $start + 9)
	$footer.Range.Fields.Add($place, 26) | Out-Null
	$place = $footer.Range
	$place.SetRange($start + 5, $start + 5)
	$footer.Range.Fields.Add($place, 33) | Out-Null
	$footer.Range.ParagraphFormat.Alignment = 1
	Save-Document $d "word-styles.docx"

	# 3. Tables: header row, merged cells, shading, borders, alignment.
	$d = $word.Documents.Add()
	$s = $word.Selection
	$s.TypeText("A table:")
	$s.TypeParagraph()
	$t = $d.Tables.Add($s.Range, 4, 3)
	$t.Borders.Enable = 1
	for ($r = 1; $r -le 4; $r++) {
		for ($c = 1; $c -le 3; $c++) {
			$t.Cell($r, $c).Range.Text = "R$r C$c"
		}
	}
	$t.Rows.Item(1).HeadingFormat = -1
	$t.Rows.Item(1).Shading.BackgroundPatternColor = 15132390	# light grey
	$t.Cell(3, 1).Shading.BackgroundPatternColor = 10092543	# yellow
	$t.Cell(3, 2).VerticalAlignment = 1
	$t.Cell(3, 3).Merge($t.Cell(4, 3))
	$t.Cell(2, 1).Merge($t.Cell(2, 2))
	$t.Cell(2, 1).Range.Text = "Two columns"
	$t.Cell(3, 3).Range.Text = "Two rows"
	$s.EndKey(6) | Out-Null
	$s.TypeParagraph()
	$s.TypeText("After the table.")
	Save-Document $d "word-tables.docx"

	# 4. Pictures: inline with a caption, and one at the right with text
	# beside it.
	$d = $word.Documents.Add()
	$s = $word.Selection
	$s.TypeText("An inline picture:")
	$s.TypeParagraph()
	$s.ParagraphFormat.Alignment = 1
	$inline = $s.InlineShapes.AddPicture($Picture)
	$inline.Width = 96
	$inline.Height = 96
	$inline.AlternativeText = "The R5 pebble"
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-35)	# Caption
	$s.ParagraphFormat.Alignment = 1
	$s.TypeText("The picture's caption")
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-1)
	$s.TypeText("A paragraph with a picture at its right that the text " +
		"runs beside. It goes on for a while so that it wraps round the " +
		"picture on more than one line, as text beside a picture does in a " +
		"letter or a report.")
	# An inline picture at the start of that paragraph, made a floating
	# one: anchored to this paragraph (an Anchor range passed to
	# Shapes.AddPicture is lost on the way through COM).
	$start = $d.Paragraphs.Last.Range.Start
	$place = $d.Range($start, $start)
	$floating = $d.InlineShapes.AddPicture($Picture, $false, $true, $place)
	$floating.Width = 72
	$floating.Height = 72
	$shape = $floating.ConvertToShape()
	$shape.WrapFormat.Type = 0
	$shape.Left = -999996
	$shape.Top = 0
	Save-Document $d "word-pictures.docx"

	# 5. Sections: a landscape section in two columns after a portrait one.
	$d = $word.Documents.Add()
	$s = $word.Selection
	$s.TypeText("Section one, portrait.")
	$s.TypeParagraph()
	$s.InsertBreak(2)
	$s.TypeText("Section two, landscape, in two columns. " * 30)
	$section = $d.Sections.Item(2)
	$section.PageSetup.Orientation = 1
	$section.PageSetup.TextColumns.SetCount(2)
	Save-Document $d "word-sections.docx"

	# 6. References (round 4b): a table of contents, a bookmark with
	# cross-references to it, links, a footnote and an endnote.
	$d = $word.Documents.Add()
	$s = $word.Selection
	$s.Style = $d.Styles.Item(-2)	# Heading 1
	$s.TypeText("Introduction")
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-1)
	$s.TypeText("A web link: ")
	$d.Hyperlinks.Add($s.Range, "https://example.org/", "", "",
		"example.org") | Out-Null
	$s.TypeText(". A footnote here")
	$note = $d.Footnotes.Add($s.Range)
	$note.Range.Text = "The text of the footnote."
	$s.EndKey(6) | Out-Null
	$s.TypeText(" and an endnote here")
	$note = $d.Endnotes.Add($s.Range)
	$note.Range.Text = "The text of the endnote."
	$d.Range($d.Content.End - 1, $d.Content.End - 1).Select()
	$s = $word.Selection
	$s.TypeText(".")
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-3)	# Heading 2
	$s.TypeText("The target")
	$d.Bookmarks.Add("Target", $d.Paragraphs.Last.Range) | Out-Null
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-1)
	$s.InsertBreak(7)
	$s.Style = $d.Styles.Item(-2)
	$s.TypeText("References")
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-1)
	$s.TypeText("Its text: ")
	$s.InsertCrossReference(2, -1, "Target", $true)
	$s.TypeText(", its page: ")
	$s.InsertCrossReference(2, 7, "Target", $true)
	$s.TypeText(", where it is: ")
	$s.InsertCrossReference(2, 15, "Target", $true)
	$s.TypeText(", and a link to it: ")
	$d.Hyperlinks.Add($s.Range, "", "Target", "", "the target") | Out-Null
	$s.TypeText(".")
	$toc = $d.TablesOfContents.Add($d.Range(0, 0), $true, 1, 3)
	$toc.Update()
	Save-Document $d "word-references.docx"

	# 7. Drawings (round 4b): a text box, a rectangle, an ellipse, an
	# arrow, a star (which Quill cannot draw) and a column chart.
	$d = $word.Documents.Add()
	$s = $word.Selection
	$s.TypeText("Drawings follow.")
	$s.TypeParagraph()
	$box = $d.Shapes.AddTextbox(1, 72, 120, 200, 50)
	$box.TextFrame.TextRange.Text = "Text in a box"
	$box.AlternativeText = "A text box"
	$rectangle = $d.Shapes.AddShape(1, 72, 190, 120, 60)
	$rectangle.Fill.ForeColor.RGB = 10092543	# yellow
	$rectangle.Line.ForeColor.RGB = 255	# red
	$rectangle.Line.Weight = 2
	$d.Shapes.AddShape(9, 220, 190, 120, 60) | Out-Null
	$arrow = $d.Shapes.AddLine(72, 270, 272, 300)
	$arrow.Line.EndArrowheadStyle = 2
	$d.Shapes.AddShape(92, 360, 190, 60, 60) | Out-Null
	$s.EndKey(6) | Out-Null
	$s.TypeText("A chart:")
	$s.TypeParagraph()
	$chart = $s.InlineShapes.AddChart2(-1, 51).Chart
	$chart.ChartData.Workbook.Close()
	$chart.HasTitle = $true
	$chart.ChartTitle.Text = "Sales"
	Save-Document $d "word-drawings.docx"

	# 8. What Quill cannot keep: a comment, tracked changes and an
	# equation.
	$d = $word.Documents.Add()
	$s = $word.Selection
	$s.TypeText("A paragraph with a comment.")
	$d.Comments.Add($d.Paragraphs.Item(1).Range, "A comment") | Out-Null
	$d.Range($d.Content.End - 1, $d.Content.End - 1).Select()
	$s = $word.Selection
	$s.TypeParagraph()
	$s.TypeText("An equation: ")
	$start = $s.Start
	$s.TypeText("a+b=c")
	$d.OMaths.Add($d.Range($start, $s.Start)) | Out-Null
	$d.Range($d.Content.End - 1, $d.Content.End - 1).Select()
	$s = $word.Selection
	$s.TypeParagraph()
	$d.TrackRevisions = $true
	$s.TypeText("Text typed with tracked changes on.")
	$d.TrackRevisions = $false
	Save-Document $d "word-lost.docx"

	# 9. Round 6: tracked changes and comments by two authors, a reply and
	# a resolved comment.
	$d = $word.Documents.Add()
	$s = $word.Selection
	$s.TypeText("The first paragraph stays as it was written.")
	$s.TypeParagraph()
	$s.TypeText("Some words in this paragraph will be deleted later.")
	$s.TypeParagraph()
	$s.TypeText("This sentence gets a new look.")
	$s.TypeParagraph()
	$s.TypeText("The last paragraph has two comments.")
	# The author name is a Word setting: put it back afterwards.
	# Signed in to Office, Word takes the account's name unless told to use
	# the local one.
	$userName = $word.UserName
	$useLocal = $word.Options.UseLocalUserInfo
	$word.Options.UseLocalUserInfo = $true
	$word.UserName = "Ada Reviewer"
	$d.TrackRevisions = $true
	$r = $d.Paragraphs.Item(1).Range
	$r.SetRange($r.End - 2, $r.End - 2)
	$r.InsertAfter(" and gets new words")
	$r = $d.Paragraphs.Item(2).Range
	$r.SetRange($r.Start + 5, $r.Start + 11)
	$r.Delete() | Out-Null
	$d.Paragraphs.Item(3).Range.Font.Bold = 1
	$word.UserName = "Ben Editor"
	$r = $d.Paragraphs.Item(4).Range
	$r.InsertParagraphAfter()
	$d.Paragraphs.Item(5).Range.InsertBefore("Ben added this paragraph.")
	$d.TrackRevisions = $false
	$word.UserName = $userName
	$word.Options.UseLocalUserInfo = $useLocal
	$r = $d.Paragraphs.Item(4).Range
	$first = $d.Comments.Add($d.Range($r.Start, $r.Start + 8),
		"Is this the right word?")
	$first.Author = "Ada Reviewer"
	$first.Initial = "AR"
	$reply = $first.Replies.Add($first.Scope, "Yes, I think so.")
	$reply.Author = "Ben Editor"
	$reply.Initial = "BE"
	$second = $d.Comments.Add($d.Range($r.Start + 13, $r.Start + 26),
		"Settled.")
	$second.Author = "Ben Editor"
	$second.Initial = "BE"
	$second.Done = $true
	$d.TrackRevisions = $true
	Set-Property $d "Author" "R5 Tester"
	Save-Document $d "word-review.docx"
} finally {
	$word.Quit([ref]0)
	[System.Runtime.InteropServices.Marshal]::ReleaseComObject($word) | Out-Null
}
