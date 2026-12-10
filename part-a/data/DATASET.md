# BBCSports corpus

`data/bbcsport.zip` contains the **complete BBCSports corpus** distributed through the COMP1028
Moodle page (`bbcsport.zip`). Only 10 sample documents are committed loose in `data/corpus/` so
that the program runs out of the box while the repository stays small.

| Class | Documents |
|---|---|
| athletics | 101 |
| cricket | 124 |
| football | 265 |
| rugby | 147 |
| tennis | 100 |
| **total** | **737** |

Total size: 1.4 MB. `data/corpus_manifest.txt` currently lists the 10 sample files only.

## Naming

Original files are `bbcsport/<class>/NNN.txt`, and names repeat across classes (every class has
`001.txt`). They are stored as `<class>_<name>.txt`:

```
athletics_001.txt
cricket_001.txt
football_001.txt
rugby_001.txt
tennis_001.txt
```

This keeps names unique and makes the class readable in search results.

## Restoring the full corpus

```powershell
Expand-Archive data\bbcsport.zip -DestinationPath data -Force
Get-ChildItem data\corpus -Filter *.txt | Select-Object -ExpandProperty Name |
  Set-Content data\corpus_manifest.txt -Encoding UTF8
```

The zip contains a `corpus/` folder, so extracting into `data` restores `data/corpus/*.txt`
directly.

## Rebuilding the corpus from the original Moodle zip

```powershell
$src = "path\to\bbcsport"      # extracted from the Moodle bbcsport.zip
$dst = "data\corpus"
Get-ChildItem $src -Directory | ForEach-Object {
  $class = $_.Name
  Get-ChildItem $_.FullName -Filter *.txt | ForEach-Object {
    Copy-Item $_.FullName (Join-Path $dst "$class`_$($_.Name)")
  }
}
```

## Manifest format

```
# lines starting with '#' are comments, blank lines are ignored
athletics_001.txt
athletics_002.txt
```

File names are sorted before document IDs are assigned, so the same manifest always produces the
same IDs — this is what makes search results reproducible.

## Measured on the full corpus

| Metric | Result |
|---|---|
| Documents | 737 |
| Normalized terms | 260,080 |
| Load + tokenize | 135–149 ms (5 runs, warm cache) |
| Throughput | ~1.7–1.9 M terms/s |
| Document metadata | 577,808 B (784 B per document) |
