# CSV and TSV format guide

The library reads UTF-8 CSV and TSV. Select the mode explicitly for byte and
reader APIs. File APIs can use automatic mode selection from the
case-insensitive `.csv` or `.tsv` extension. The library never guesses from
the contents.

## Fields and records

- CSV separates fields with commas. TSV separates them with horizontal tabs.
- Double quotes enclose fields containing a delimiter, a quote, or a line
  break. Double an interior quote, as in `"She said ""hello"""`.
- Records use LF or CRLF. A final record may omit its line ending. A bare CR
  is invalid, including inside a quoted field.
- Quoted line breaks become LF in cell values. A leading UTF-8 BOM is accepted
  and omitted from cell values. Other bytes must form valid UTF-8.
- Blank lines are invalid. Use `""` for a single empty field. Empty fields
  between delimiters and after a trailing delimiter are valid.
- C0 controls and DEL are rejected as data, except LF inside quoted fields and
  the TSV delimiter inside quoted TSV fields. A tab is invalid in a CSV field.

For example, this CSV contains two data rows and a quoted comma.

```csv
name,note
Ada,"first, programmer"
Grace,
```

## Headers and row widths

Header handling is explicit. With a header, the first record supplies
nonempty, unique column names. Names are compared exactly. Without a header,
all records are data and columns have indexes only. An empty source has no
header or rows.

By default, every data row must match the header width or, without a header,
the width of the first row. Choose a ragged policy when your input needs
recovery.

| Policy | Short rows | Long rows |
| --- | --- | --- |
| `error` | Reject | Reject |
| `pad-empty` | Fill missing cells with empty strings | Reject |
| `truncate` | Reject | Discard extra fields |

Cells are strings. An empty cell is a valid empty string. Convert numbers and
dates in your application as needed.

## Canonical output and original bytes

Canonical output uses LF record endings and quotes fields when needed. It
includes a final LF for nonempty tables and omits the leading BOM. Padding
and truncation affect the canonical output. To preserve the original bytes,
including quote spelling, line endings, and discarded fields, parse with a
lossless entry point and use the source tree's identity bytes.

See the [API guide](table-api.md) for limits, errors, and source spans.
