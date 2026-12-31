param(
	[string]$RepoRoot = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = 'Stop'

function Get-FormatSpecifiers([string]$text) {
	# Remove escaped literal %% first, then extract printf conversion specifiers.
	$clean = $text -replace '%%', ''
	$matches = [regex]::Matches($clean, '%(?:[-+ #0]*)(?:\*|\d+)?(?:\.(?:\*|\d+))?(?:hh|h|ll|l|I64|I32|I|z|t|j)?[diuoxXfFeEgGaAcspnS]')
	$specs = @()
	foreach ($m in $matches) { $specs += $m.Value }
	return ($specs -join '|')
}

$resourceH = Join-Path $RepoRoot 'src\resource.h'
$resourceRc = Join-Path $RepoRoot 'src\resource.rc'
$lngPath = Join-Path $RepoRoot 'bin\memreduct.lng'
$ruIniPath = Join-Path $RepoRoot 'bin\i18n\Russian.ini'
$examplePath = Join-Path $RepoRoot 'bin\i18n\!example.txt'

# 1. Parse IDS_* -> numeric ID from src/resource.h
$idByName = @{}
$nameById = @{}
foreach ($line in [System.IO.File]::ReadAllLines($resourceH)) {
	if ($line -match '^\s*#define\s+(IDS_[A-Z0-9_]+)\s+(\d+)\s*$') {
		$name = $Matches[1]
		$num = [int]$Matches[2]
		if ($nameById.ContainsKey($num)) {
			throw "Duplicate string ID $num in resource.h ($($nameById[$num]) and $name)"
		}
		$idByName[$name] = $num
		$nameById[$num] = $name
	}
}

# 2. Parse STRINGTABLE entries from src/resource.rc
$rcStrings = @{}
$inStringTable = $false
foreach ($line in [System.IO.File]::ReadAllLines($resourceRc)) {
	if ($line -match '^\s*STRINGTABLE\b') { $inStringTable = $true; continue }
	if ($inStringTable -and $line -match '^\s*\}\s*$') { $inStringTable = $false; continue }
	if ($inStringTable -and $line -match '^\s*(IDS_[A-Z0-9_]+)\s+"((?:""|[^"])*)"\s*$') {
		$name = $Matches[1]
		$val = $Matches[2] -replace '""', '"'
		if (-not $idByName.ContainsKey($name)) {
			throw "STRINGTABLE symbol $name is not defined in resource.h"
		}
		$rcStrings[$idByName[$name]] = $val
	}
}

if ($rcStrings.Count -eq 0) {
	throw "No STRINGTABLE entries parsed from $resourceRc"
}

# 3. Verify UTF-16LE BOM and structure of bin/memreduct.lng
$rawBytes = [System.IO.File]::ReadAllBytes($lngPath)
if ($rawBytes.Length -lt 4 -or $rawBytes[0] -ne 0xFF -or $rawBytes[1] -ne 0xFE) {
	throw "$lngPath must start with UTF-16LE BOM (FF FE)"
}

$utf16le = [System.Text.UnicodeEncoding]::new($false, $true)
$lngText = [System.IO.File]::ReadAllText($lngPath, $utf16le)
if ($lngText -match "(?<!`r)`n") {
	throw "$lngPath contains bare LF line endings (expected CRLF)"
}

$sections = @{}
$currentSection = $null
$lineNo = 0
foreach ($line in ($lngText -split "`r`n")) {
	$lineNo++
	if ($line -eq '' -or $line.StartsWith(';')) { continue }
	if ($line -match '^\[([^\]]+)\]$') {
		$currentSection = $Matches[1]
		if ($currentSection -notmatch '^[\x20-\x7E]+$') {
			throw "$lngPath line $lineNo : non-ASCII section header [$currentSection]"
		}
		if ($sections.ContainsKey($currentSection)) {
			throw "$lngPath line $lineNo : duplicate section [$currentSection]"
		}
		$sections[$currentSection] = @{}
		continue
	}
	if (-not $currentSection) {
		throw "$lngPath line $lineNo : key/value outside any section: $line"
	}
	$eq = $line.IndexOf('=')
	if ($eq -le 0) {
		throw "$lngPath line $lineNo : invalid line in [$currentSection]: $line"
	}
	$key = $line.Substring(0, $eq)
	$val = $line.Substring($eq + 1)
	if ($key -notmatch '^\d{3}$') {
		throw "$lngPath line $lineNo : key '$key' in [$currentSection] is not 3-digit numeric"
	}
	if ($sections[$currentSection].ContainsKey($key)) {
		throw "$lngPath line $lineNo : duplicate key '$key' in [$currentSection]"
	}
	$sections[$currentSection][$key] = $val
}

if (-not $sections.ContainsKey('Russian')) {
	throw "$lngPath is missing [Russian] section"
}

$ru = $sections['Russian']
if (-not $ru.ContainsKey('000') -or $ru['000'] -notmatch '^\d{9,}$') {
	throw "$lngPath [Russian] is missing valid timestamp key 000"
}

$errors = New-Object System.Collections.Generic.List[string]

# 4. Check [Russian] completeness and format specifiers against resource.rc
foreach ($id in ($rcStrings.Keys | Sort-Object)) {
	$key = '{0:D3}' -f $id
	$sym = $nameById[$id]
	if (-not $ru.ContainsKey($key) -or [string]::IsNullOrWhiteSpace($ru[$key])) {
		$errors.Add("Missing [Russian] key $key ($sym) in memreduct.lng")
		continue
	}
	$expectedFmt = Get-FormatSpecifiers $rcStrings[$id]
	$actualFmt = Get-FormatSpecifiers $ru[$key]
	if ($expectedFmt -ne $actualFmt) {
		$errors.Add("Format specifier mismatch in [Russian] $key ($sym): expected '$expectedFmt', got '$actualFmt'")
	}
}

# 5. Check format specifiers across all other sections for keys that exist in resource.rc
foreach ($secName in ($sections.Keys | Sort-Object)) {
	if ($secName -eq 'Russian') { continue }
	$sec = $sections[$secName]
	foreach ($key in $sec.Keys) {
		if ($key -eq '000') { continue }
		$num = [int]$key
		if (-not $rcStrings.ContainsKey($num)) { continue }
		$expectedFmt = Get-FormatSpecifiers $rcStrings[$num]
		$actualFmt = Get-FormatSpecifiers $sec[$key]
		if ($expectedFmt -ne $actualFmt) {
			$errors.Add("Format specifier mismatch in [$secName] $key ($($nameById[$num])): expected '$expectedFmt', got '$actualFmt'")
		}
	}
}

# 6. Check bin/i18n/Russian.ini and bin/i18n/!example.txt match resource.rc and memreduct.lng [Russian]
foreach ($iniFile in @($ruIniPath, $examplePath)) {
	$iniMap = @{}
	foreach ($line in [System.IO.File]::ReadAllLines($iniFile, [System.Text.Encoding]::UTF8)) {
		if ($line -match '^(IDS_[A-Z0-9_]+)=(.*)$') {
			$sym = $Matches[1]
			if ($iniMap.ContainsKey($sym)) {
				$errors.Add("Duplicate key $sym in $iniFile")
			}
			$iniMap[$sym] = $Matches[2]
		}
	}
	foreach ($id in ($rcStrings.Keys | Sort-Object)) {
		$sym = $nameById[$id]
		if (-not $iniMap.ContainsKey($sym) -or [string]::IsNullOrWhiteSpace($iniMap[$sym])) {
			$errors.Add("Missing key $sym in $iniFile")
			continue
		}
		$expectedFmt = Get-FormatSpecifiers $rcStrings[$id]
		$actualFmt = Get-FormatSpecifiers $iniMap[$sym]
		if ($expectedFmt -ne $actualFmt) {
			$errors.Add("Format specifier mismatch in $iniFile $sym : expected '$expectedFmt', got '$actualFmt'")
		}
		if ($iniFile -eq $ruIniPath) {
			$key = '{0:D3}' -f $id
			if ($ru.ContainsKey($key) -and $ru[$key] -ne $iniMap[$sym]) {
				$errors.Add("Russian.ini vs memreduct.lng mismatch on $key ($sym)")
			}
		}
	}
}

if ($errors.Count -gt 0) {
	foreach ($err in $errors) {
		[Console]::Error.WriteLine("LNG CHECK FAILED: $err")
	}
	exit 1
}

Write-Host ("LNG check passed: {0} STRINGTABLE strings, {1} languages, [Russian] 100% complete and synchronized" -f $rcStrings.Count, $sections.Count)
exit 0
