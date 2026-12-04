# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Writan round 4: Word test files. Drives Microsoft Word on Windows (COM) to
# write a set of .docx files into generated/writan-docx, each with a PDF of
# how Word lays it out. With -Check, opens the .docx files Writan wrote
# (generated/writan-docx/up/*.docx) in Word and writes a PDF of each, so a
# file Word cannot open shows up as an error.
#
# Built-in styles are chosen by Word's constants, not by name, so the script
# works in a Word of any language.

param(
	[string]$OutDir = (Join-Path $PSScriptRoot "..\generated\writan-docx"),
	[string]$Picture = (Join-Path $PSScriptRoot `
		"..\distro\artwork\boot_splash\icons-src\png\1.png"),
	[switch]$Check,
	# What -Check opens; the default is -OutDir\up. -CheckDir -OutDir
	# counts the same things in Word's own samples, to compare.
	[string]$CheckDir = "",
	# Opens every .odt in -OutDir (a ZIP-flag probe). Not a sample.
	[switch]$ZipProbe
)

$ErrorActionPreference = 'Stop'
$script:userName = $null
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
		if ($CheckDir -eq "") { $CheckDir = Join-Path $OutDir "up" }
		# The .odt files are ones Writan saved: Word must open them (#4864).
		$files = Get-ChildItem (Join-Path $CheckDir "*") -Include *.docx, *.odt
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
				# Round 2 of Word and OpenDocument: what must be kept.
				$header = $document.Sections.Item(1).Headers.Item(1)
				$rightToLeft = 0
				foreach ($paragraph in $document.Paragraphs) {
					if ($paragraph.ReadingOrder -eq 0) { $rightToLeft++ }
				}
				# The first page's and even pages' headers, when there are.
				$setup = $document.Sections.Item(1).PageSetup
				$pages2 = ""
				if ($setup.DifferentFirstPageHeaderFooter) {
					$text = $document.Sections.Item(1).Headers.Item(2).Range.Text
					$pages2 += ", first header '$($text.Trim())'"
				}
				if ($setup.OddAndEvenPagesHeaderFooter) {
					$text = $document.Sections.Item(1).Headers.Item(3).Range.Text
					$pages2 += ", even header '$($text.Trim())'"
				}
				$shapeNames = @()
				for ($i = 1; $i -le $header.Shapes.Count; $i++) {
					try {
						$shape = $header.Shapes.Item($i)
						$shapeNames += "$($shape.Name)/$($shape.Type)"
					} catch {
						$shapeNames += "?$i"
					}
				}
				if ($shapeNames.Count -gt 0) {
					$pages2 += ", header shapes: $($shapeNames -join ' ')"
				}
				$kept = ("$($document.Fields.Count) fields, " +
					"$($document.OMaths.Count) equations, " +
					"$($document.ContentControls.Count) controls, " +
					"$($document.FormFields.Count) form fields, " +
					"$($document.Variables.Count) variables, " +
					"$($document.CustomXMLParts.Count) XML parts, " +
					"$($header.Shapes.Count) header shapes, " +
					"$rightToLeft right-to-left paragraphs$pages2")
				$document.Close([ref]0)
				Write-Output ("ok $($file.Name): $pages pages, $revisions " +
					"changes, $comments comments ($resolved resolved), $kept")
			} catch {
				Write-Output "FAILED $($file.Name): $($_.Exception.Message)"
			}
		}
		return
	}

	# Word puts its user name in every file it saves (last modified by),
	# and signed in to Office the account's name: a test name instead.
	$script:userName = $word.UserName
	$script:useLocal = $word.Options.UseLocalUserInfo
	$word.Options.UseLocalUserInfo = $true
	$word.UserName = "R5 Tester"

	# 1. Text: character and paragraph properties, tabs, breaks, the
	# title and author.
	$d = $word.Documents.Add()
	Set-Property $d "Title" "Writan text test"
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
	# arrow, a star (which Writan cannot draw) and a column chart.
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

	# 8. What Writan cannot keep: a comment, tracked changes and an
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

	# 10. Round 1: hidden text, capitals, spacing, raised text, contextual
	# spacing, a border and shading, first and even headers, fields, a
	# "1.1" list, subject and keywords, and a row height.
	$d = $word.Documents.Add()
	Set-Property $d "Title" "Writan format test"
	Set-Property $d "Author" "R5 Tester"
	Set-Property $d "Subject" "Formats Writan keeps"
	Set-Property $d "Keywords" "writan, docx, odt"
	$s = $word.Selection
	Add-Run $d "Shown, " $null
	Add-Run $d "hidden" { param($r) $r.Font.Hidden = 1 }
	Add-Run $d ", " $null
	Add-Run $d "Small Capitals" { param($r) $r.Font.SmallCaps = 1 }
	Add-Run $d ", " $null
	Add-Run $d "capitals" { param($r) $r.Font.AllCaps = 1 }
	Add-Run $d ", " $null
	Add-Run $d "spaced out" { param($r) $r.Font.Spacing = 3 }
	Add-Run $d ", " $null
	Add-Run $d "raised" { param($r) $r.Font.Position = 4 }
	Add-Run $d " and " $null
	Add-Run $d "lowered" { param($r) $r.Font.Position = -3 }
	Add-Run $d "." $null
	Set-Formats $d
	$s.TypeParagraph()
	# Contextual spacing is a style setting in Word's interface.
	$close = $d.Styles.Add("Writan close", 1)
	$close.ParagraphFormat.SpaceAfter = 18
	$close.NoSpaceBetweenParagraphsOfSameStyle = $true
	$s.Style = $close
	$s.TypeText("Two paragraphs with no space between them,")
	$s.TypeParagraph()
	$s.TypeText("because they have the same style.")
	$s.TypeParagraph()
	$s.Style = $d.Styles.Item(-1)
	# The border and tint go on at the end: the next paragraph would take
	# them over, and taking them off there takes them off this one too.
	$s.TypeText("A paragraph with a border and a grey tint.")
	$s.TypeParagraph()
	$s.TypeText("Date: ")
	$s.Fields.Add($s.Range, 31) | Out-Null	# DATE
	$s.EndKey(6) | Out-Null
	$s.TypeText(", time: ")
	$s.Fields.Add($s.Range, 32) | Out-Null	# TIME
	$s.EndKey(6) | Out-Null
	$s.TypeText(", author: ")
	$s.Fields.Add($s.Range, 17) | Out-Null	# AUTHOR
	$s.EndKey(6) | Out-Null
	$s.TypeText(", title: ")
	$s.Fields.Add($s.Range, 15) | Out-Null	# TITLE
	$s.EndKey(6) | Out-Null
	$s.TypeText(", file: ")
	$s.Fields.Add($s.Range, 29) | Out-Null	# FILENAME
	$s.EndKey(6) | Out-Null
	$s.TypeText(".")
	$s.TypeParagraph()
	# A list whose second level counts 1.1, 1.2.
	$template = $d.ListTemplates.Add($true)
	$template.ListLevels.Item(1).NumberFormat = "%1."
	$template.ListLevels.Item(1).NumberStyle = 0
	$template.ListLevels.Item(2).NumberFormat = "%1.%2"
	$template.ListLevels.Item(2).NumberStyle = 0
	$s.Range.ListFormat.ApplyListTemplate($template, $false)
	$s.TypeText("Chapter")
	$s.TypeParagraph()
	$s.Range.ListFormat.ListIndent()
	$s.TypeText("Part 1.1")
	$s.TypeParagraph()
	$s.TypeText("Part 1.2")
	$s.TypeParagraph()
	$s.Range.ListFormat.RemoveNumbers()
	$t = $d.Tables.Add($s.Range, 3, 2)
	$t.Borders.Enable = 1
	for ($r = 1; $r -le 3; $r++) {
		$t.Cell($r, 1).Range.Text = "Row $r"
	}
	$t.Rows.Item(2).HeightRule = 1	# at least
	$t.Rows.Item(2).Height = 54
	$t.Rows.Item(2).AllowBreakAcrossPages = 0
	$t.Cell(2, 2).Range.Text = "At least 54 points, not split"
	$s.EndKey(6) | Out-Null
	$s.TypeParagraph()
	$s.InsertBreak(7)
	$s.TypeText("Page 2 has the even header.")
	$s.InsertBreak(7)
	$s.TypeText("Page 3 has the odd header.")
	$d.PageSetup.DifferentFirstPageHeaderFooter = -1
	$d.PageSetup.OddAndEvenPagesHeaderFooter = -1
	$section = $d.Sections.Item(1)
	$section.Headers.Item(1).Range.Text = "Odd page header"
	$section.Headers.Item(2).Range.Text = "First page header"
	$section.Headers.Item(3).Range.Text = "Even page header"
	foreach ($paragraph in $d.Paragraphs) {
		if ($paragraph.Range.Text.StartsWith("A paragraph with a border")) {
			$paragraph.Borders.Enable = 1
			$paragraph.Shading.BackgroundPatternColor = 15132390
		}
	}
	Save-Document $d "word-format.docx"

	# 11. Round 1: an object Writan cannot read, with only a fallback
	# picture. Word writes none of its own for a plain picture, so the
	# saved file is edited: the picture becomes the fallback of a choice
	# that needs a namespace no reader knows.
	$d = $word.Documents.Add()
	$s = $word.Selection
	$s.TypeText("An object with only a fallback picture:")
	$s.TypeParagraph()
	$inline = $s.InlineShapes.AddPicture($Picture)
	$inline.Width = 96
	$inline.Height = 96
	$s.TypeParagraph()
	$s.TypeText("After it.")
	Save-Document $d "word-fallback.docx"
	$path = Join-Path $OutDir "word-fallback.docx"
	Add-Type -AssemblyName System.IO.Compression.FileSystem
	$zip = [IO.Compression.ZipFile]::Open($path, "Update")
	try {
		$entry = $zip.GetEntry("word/document.xml")
		$reader = New-Object IO.StreamReader($entry.Open())
		$xml = $reader.ReadToEnd()
		$reader.Close()
		$start = $xml.IndexOf("<w:drawing>")
		$end = $xml.IndexOf("</w:drawing>") + "</w:drawing>".Length
		if ($start -lt 0 -or $end -lt $start) {
			throw "word-fallback.docx: no w:drawing to wrap"
		}
		$drawing = $xml.Substring($start, $end - $start)
		$xml = $xml.Substring(0, $start) + "<mc:AlternateContent>" +
			"<mc:Choice Requires=`"r5t`"><r5t:object/></mc:Choice>" +
			"<mc:Fallback>" + $drawing + "</mc:Fallback>" +
			"</mc:AlternateContent>" + $xml.Substring($end)
		$xml = $xml.Replace("<w:document ",
			"<w:document xmlns:r5t=`"urn:r5os:writan-test`" ")
		$entry.Delete()
		$entry = $zip.CreateEntry("word/document.xml")
		$writer = New-Object IO.StreamWriter($entry.Open(),
			(New-Object Text.UTF8Encoding($false)))
		$writer.Write($xml)
		$writer.Close()
	} finally {
		$zip.Dispose()
	}
	# Word must still open it, and shows the fallback.
	$d = $word.Documents.Open($path, $false, $true, $false)
	$d.ExportAsFixedFormat([IO.Path]::ChangeExtension($path, ".pdf"), 17)
	$d.Close([ref]0)
	Write-Output "edited $path"

	# 12. Round 2: what Writan keeps without understanding it: an
	# equation, content controls, form fields, a field Writan does not
	# read, a watermark and a right-to-left paragraph.
	$d = $word.Documents.Add()
	Set-Property $d "Author" "R5 Tester"
	$s = $word.Selection
	$s.TypeText("An equation: ")
	$start = $s.Start
	$s.TypeText("a^2+b^2=c^2")
	$math = $d.OMaths.Add($d.Range($start, $s.Start))
	$math.OMaths.Item(1).BuildUp()
	$s.EndKey(6) | Out-Null
	$s.TypeParagraph()
	# The text is typed first; controls and fields go in afterwards, the
	# last first, so the places before them stay where they are. Typing
	# after a control at the end of the document would type into it.
	$s.TypeText("A text control: ")
	$name = $s.Start
	$s.TypeText("type here")
	$nameEnd = $s.Start
	$s.TypeText(", a check box: ")
	$tick = $s.Start
	$s.TypeText(".")
	$s.TypeParagraph()
	$blockStart = $s.Start
	$s.TypeText("Two paragraphs in one rich text control,")
	$s.TypeParagraph()
	$s.TypeText("which stay editable.")
	$blockEnd = $s.Start
	$s.TypeParagraph()
	$s.TypeText("Form fields: ")
	$text = $s.Start
	$s.TypeText(", ")
	$ticked = $s.Start
	$s.TypeText(", ")
	$choice = $s.Start
	$s.TypeText(". A field Writan does not read: ")
	$property = $s.Start
	$s.TypeText(".")
	$s.TypeParagraph()
	$d.Fields.Add($d.Range($property, $property), -1,
		"DOCPROPERTY Subject", $false) | Out-Null
	$field = $d.FormFields.Add($d.Range($choice, $choice), 83)	# drop-down
	$field.DropDown.ListEntries.Add("First") | Out-Null
	$field.DropDown.ListEntries.Add("Second") | Out-Null
	$field.DropDown.Value = 2
	$field = $d.FormFields.Add($d.Range($ticked, $ticked), 71)	# check box
	$field.CheckBox.Value = $true
	$field = $d.FormFields.Add($d.Range($text, $text), 70)	# text input
	$field.Result = "filled in"
	$block = $d.ContentControls.Add(0, $d.Range($blockStart, $blockEnd))
	$block.Title = "Block"
	$box = $d.ContentControls.Add(8, $d.Range($tick, $tick))
	$box.Checked = $true
	$control = $d.ContentControls.Add(1, $d.Range($name, $nameEnd))
	$control.Title = "Name"
	$control.Tag = "name"
	$d.Range($d.Content.End - 1, $d.Content.End - 1).Select()
	$s = $word.Selection
	# Hebrew "shalom olam" (hello world), right to left.
	$hebrew = -join ([char[]](0x05E9, 0x05DC, 0x05D5, 0x05DD, 0x20,
		0x05E2, 0x05D5, 0x05DC, 0x05DD))
	$s.TypeText("$hebrew 123")
	$d.Paragraphs.Last.ReadingOrder = 0
	Set-Property $d "Subject" "Kept test"
	$d.Fields.Update() | Out-Null
	# The diagonal "draft" watermark, Word's own building block
	# (wdTypeWatermarks is 8; the seventh is DRAFT 1 in every language).
	$word.Templates.LoadBuildingBlocks()
	$watermark = $null
	foreach ($t in $word.Templates) {
		$entries = $t.BuildingBlockEntries
		$found = 0
		for ($k = 1; $k -le $entries.Count -and $watermark -eq $null; $k++) {
			if ($entries.Item($k).Type.Index -eq 8) {
				$found++
				if ($found -eq 7) { $watermark = $entries.Item($k) }
			}
		}
	}
	if ($watermark -eq $null) { throw "no watermark building block" }
	$header = $d.Sections.Item(1).Headers.Item(1)
	$watermark.Insert($header.Range, $true) | Out-Null
	Save-Document $d "word-kept.docx"

	# 13. Round 2: parts of the package Writan does not read: a custom XML
	# part, a document variable and a custom property, which must come
	# back unchanged when Writan saves the file as DOCX.
	$d = $word.Documents.Add()
	Set-Property $d "Author" "R5 Tester"
	$s = $word.Selection
	$s.TypeText("This document carries parts Writan does not read.")
	$d.CustomXMLParts.Add(
		"<r5:test xmlns:r5=`"urn:r5os:writan-test`">kept</r5:test>") | Out-Null
	$d.Variables.Add("R5Kept", "a document variable") | Out-Null
	$custom = $d.CustomDocumentProperties
	[System.__ComObject].InvokeMember("Add", "InvokeMethod", $null, $custom,
		@("R5Kept", $false, 4, "a custom property")) | Out-Null
	Save-Document $d "word-unread.docx"
} finally {
	if ($script:userName -ne $null) {
		$word.UserName = $script:userName
		$word.Options.UseLocalUserInfo = $script:useLocal
	}
	$word.Quit([ref]0)
	[System.Runtime.InteropServices.Marshal]::ReleaseComObject($word) | Out-Null
}
