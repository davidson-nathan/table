# Table query language

The `table` command evaluates a small, deterministic, jq-like query language
over CSV and TSV documents. This document describes version 1 of that
language.

This is a documented subset, not full jq compatibility. The builtin set is
closed, and any syntax not listed here is a query error. See
[Unsupported jq and yq syntax](#unsupported-jq-and-yq-syntax).

The command, its options, output formats, and exit statuses are described in
[Table command-line tool](table-cli.md).

## Contents

- [Values](#values)
- [Grammar](#grammar)
- [Execution model](#execution-model)
- [Paths](#paths)
- [Literals and constructors](#literals-and-constructors)
- [Operators](#operators)
- [Builtins](#builtins)
- [Ordering and equality](#ordering-and-equality)
- [Cell semantics](#cell-semantics)
- [Limits and errors](#limits-and-errors)
- [Unsupported jq and yq syntax](#unsupported-jq-and-yq-syntax)

## Values

A query value is one of six JSON-like kinds.

| Kind | Examples | Notes |
|---|---|---|
| null | `null` | Missing object keys and out-of-range indexes also produce null. Indexing or key access on null is an error. |
| boolean | `true`, `false` | Only `false` and `null` are false in a condition. |
| number | `0`, `-1`, `1.5`, `1e3` | Finite IEEE 754 double. JSON number syntax. |
| string | `"Alice"`, `"a\nb"` | Valid UTF-8. |
| array | `[1, 2]`, `["a"]` | Ordered values. |
| object | `{a: 1}`, `{"a": 1}` | String keys with values. |

CSV and TSV cells are always strings, even when their text looks numeric or
boolean. Only an explicit conversion such as `tonumber` changes a cell's kind.

## Grammar

The following EBNF is notation, not a runnable example.

```text
program = comma-expression ;
comma-expression = pipe-expression, { ",", pipe-expression } ;
pipe-expression = comparison-expression, { "|", comparison-expression } ;
comparison-expression = additive-expression,
                        [ comparison-operator, additive-expression ] ;
comparison-operator = "==" | "!=" | "<" | "<=" | ">" | ">=" ;
additive-expression = primary, { "+", primary } ;
primary = path
        | literal
        | call
        | zero-arity-builtin
        | array-constructor
        | object-constructor
        | "(", program, ")" ;
path = ".", { path-step } ;
path-step = identifier
          | "[", integer, "]"
          | "[", string, "]"
          | "[", "]" ;
call = identifier, "(", [ argument-list ], ")" ;
argument-list = pipe-expression, { ",", pipe-expression } ;
array-constructor = "[", [ pipe-expression, { ",", pipe-expression } ], "]" ;
object-constructor = "{", [ object-member, { ",", object-member } ], "}" ;
object-member = identifier, [ ":", pipe-expression ]
              | string, ":", pipe-expression ;
zero-arity-builtin = "keys" | "length" | "type" | "tostring" | "tonumber"
                    | "sort" | "unique" | "add" | "reverse" | "empty" ;
literal = null | boolean | string | number ;
```

Identifiers are ASCII letters, digits, and underscores, and do not start with a
digit. Strings use double quotes and JSON escapes. Numbers use JSON number
syntax and must be finite.

The separators in array constructors, object constructors, and function
arguments are commas. A comma-producing expression in one of those positions
must be parenthesized, for example `map((., . + 10))` or
`sort_by((.a, .b))`.

## Execution model

Every expression consumes one input value and produces an ordered stream of
zero or more results.

| Form | Behavior |
|---|---|
| `.` | Emits its input once. |
| `a \| b` | Evaluates `b` independently for each result of `a` and concatenates the outputs. |
| `a, b` | Emits every result of `a` followed by every result of `b`. |
| `a + b` | Evaluates both sides and emits one value for each left/right pair, left-major. |
| `a == b` and other comparisons | Same pairing rule as `+`. |

A missing object key or an out-of-range array index emits `null`. Applying an
object key to a non-object, an array index to a non-array, or iteration to a
non-collection is an evaluation error. This includes `null`: `.[0] | .name` on
an empty table fails because `.[0]` is `null` and `.name` cannot index it. This
is deliberate; a step never silently yields `null` for a value of the wrong
kind.

Truthiness matches jq: only `false` and `null` are false. `0`, `""`, empty
arrays, and empty objects are true.

Rows and arrays keep their source order. Row objects keep column order.
Constructed objects are sorted by key, and the `table` view envelope keeps the
order `header`, `columns`, `rows` until JSON serialization applies
`--sort-keys`.

## Paths

A path starts with `.` and continues with adjacent steps. Whitespace between
steps ends the path, and a second `.` starts a new expression, so chain paths
with `|`.

| Query | Meaning |
|---|---|
| `.` | The complete rows array or table envelope. |
| `.[0]` | The first row. |
| `.[-1]` | The last row. |
| `.[]` | Every row, or every object value. |
| `.[] \| .name` | The `name` column from every header-present row object. |
| `.[] \| .[0]` | The first cell from every headerless row array. |
| `.["display name"]` | A column whose name is not an identifier. |
| `.rows[]` | Iterate rows in the table-envelope view. |
| `.missing` | `null` when the key is absent. |
| `.[99]` | `null` when the index is out of range. |
| `.[0] \| .name` | Evaluation error when `.[0]` is `null` or not an object. |

`.a.b` and `.[0].name` are not accepted paths. Write `.a | .b` or
`.[0] | .name`.

Named access on header-present data:

```sh
printf 'name,age\nAlice,30\n' | table --mode csv --compact '.[0] | .name'
```

Expected stdout

```text
"Alice"
```

Indexed access on headerless data:

```sh
printf 'Alice,30\n' | table --mode csv --header absent --compact '.[0] | .[1]'
```

Expected stdout

```text
"30"
```

Iterating and reading one field per row:

```sh
printf 'name,age\nAlice,30\nBob,20\n' | table --mode csv --compact '.[] | .age'
```

Expected stdout

```text
"30"
"20"
```

A missing key is null:

```sh
printf 'name\nAlice\n' | table --mode csv --compact '.[0] | .missing'
```

Expected stdout

```text
null
```

Key access on `null` is an error, including null produced by an out-of-range index:

```sh
printf 'name,age\n' | table --mode csv --compact '.[0] | .name'
```

Exit status `5`, stderr

```text
table: evaluation: object key applied to non-object at byte 7 (line 1, column 8)
```

## Literals and constructors

| Form | Meaning |
|---|---|
| `null`, `true`, `false` | Literal values. |
| `"text"` | String literal with JSON escapes. |
| `123`, `-1.5`, `1e3` | Finite number literal. |
| `[expr, ...]` | Array constructor. Every result of every item is collected in order. |
| `{key: expr, ...}` | Object constructor. |
| `{"key": expr, ...}` | Object constructor with a string key. |
| `{key}` | Shorthand for `{key: .key}`. |

Array constructors flatten result streams:

```sh
table --null-input --mode csv --compact '[(1, 2), (3, 4)]'
```

Expected stdout

```text
[1,2,3,4]
```

An object member that produces several results multiplies the results into
one object per combination:

```sh
table --null-input --mode csv --compact '{a: (1, 2), b: (3, 4)}'
```

Expected stdout

```text
{"a":1,"b":3}
{"a":1,"b":4}
{"a":2,"b":3}
{"a":2,"b":4}
```

Shorthand reads the same-named field:

```sh
printf 'name,age\nAlice,30\n' | table --mode csv --compact '.[0] | {name}'
```

Expected stdout

```text
{"name":"Alice"}
```

Object constructor keys must be unique. A duplicate literal key is a query
error:

```sh
table --null-input --mode csv --compact '{a: 1, a: 2}'
```

Exit status `4`, stderr

```text
table: query: duplicate object key at byte 7 (line 1, column 8)
```

## Operators

Precedence, from lowest to highest:

| Operator | Associativity | Meaning |
|---|---|---|
| `,` | Left | Concatenate result streams. |
| `\|` | Left | Feed each left result to the right expression. |
| `==`, `!=`, `<`, `<=`, `>`, `>=` | None | One comparison only. |
| `+` | Left | Addition. |

There are no boolean operators, no `//` alternative operator, and no binary
minus, multiplication, division, or modulo. A leading `-` is part of a numeric
literal.

Comma binds looser than pipe:

```sh
table --null-input --mode csv --compact '1, 2 | . + 10'
```

Expected stdout

```text
1
12
```

`+` supports exactly these combinations:

| Left | Right | Result |
|---|---|---|
| number | number | Finite sum. |
| string | string | Concatenation. |
| array | array | Concatenation. |
| object | object | Merge. The right value wins for duplicate keys. |

Other combinations are evaluation errors. Unlike jq, `null + value` is not
defined.

```sh
table --null-input --mode csv --compact '[1, 2] + [3]'
```

Expected stdout

```text
[1,2,3]
```

Comparisons use the total order described in
[Ordering and equality](#ordering-and-equality). Both operands are evaluated
as streams:

```sh
table --null-input --mode csv --compact '(1, 2) + (10, 20)'
```

Expected stdout

```text
11
21
12
22
```

```sh
table --null-input --mode csv --compact '1 == "1"'
```

Expected stdout

```text
false
```

## Builtins

Zero-arity builtins are written bare: `keys`, not `keys()`. Parentheses on a
zero-arity builtin are a query error. `select`, `map`, `has`, and `sort_by`
require exactly one parenthesized argument. The builtin set is closed.

| Builtin | Form | Semantics |
|---|---|---|
| `select` | `select(cond)` | Emits the input once for each truthy result of `cond`. Emits nothing when there is no truthy result. |
| `map` | `map(expr)` | Input must be an array. Applies `expr` to each element and collects all results in order into one array. |
| `sort_by` | `sort_by(expr)` | Input must be an array. Sorts stably by the result stream of `expr` for each element. |
| `has` | `has(key)` | Input must be an object or array. Emits one boolean per key result. Object keys must be strings; array indexes must be non-negative integers. |
| `keys` | `keys` | Object keys in order, or array indexes `0` to `length - 1`. |
| `length` | `length` | String rune count, array length, object entry count, or `0` for null. |
| `type` | `type` | Kind name: `null`, `boolean`, `number`, `string`, `array`, or `object`. |
| `tostring` | `tostring` | Strings unchanged. Other values become compact JSON text. |
| `tonumber` | `tonumber` | Numbers unchanged. A string must be exactly one finite JSON number, with no surrounding whitespace. |
| `sort` | `sort` | Input must be an array. Stable ascending sort by the total order. |
| `unique` | `unique` | Input must be an array. Sorts, then removes adjacent equal values. |
| `add` | `add` | Input must be an array. Folds with `+`. An empty array produces `null`. |
| `reverse` | `reverse` | Reverses an array, or a string by Unicode code points. |
| `empty` | `empty` | Emits no results. |

Filtering rows:

```sh
printf 'name,age\nAlice,30\nBob,20\n' | table --mode csv --compact '[.[] | select(.age == "30") | .name]'
```

Expected stdout

```text
["Alice"]
```

Mapping rows:

```sh
printf 'name,age\nAlice,30\nBob,20\n' | table --mode csv --compact 'map(.name)'
```

Expected stdout

```text
["Alice","Bob"]
```

Metadata builtins:

```sh
table --null-input --mode csv --compact '{k: ({a: 1, b: 2} | keys), n: ("héllo" | length), t: (1 | type)}'
```

Expected stdout

```text
{"k":["a","b"],"n":5,"t":"number"}
```

Explicit conversion:

```sh
table --null-input --mode csv --compact '["10", 20] | map(tonumber)'
```

Expected stdout

```text
[10,20]
```

```sh
table --null-input --mode csv --compact '123 | tostring'
```

Expected stdout

```text
"123"
```

Sorting, uniqueness, reduction, and reversal:

```sh
table --null-input --mode csv --compact '[{a: 2}, {a: 1}] | sort_by(.a)'
```

Expected stdout

```text
[{"a":1},{"a":2}]
```

```sh
table --null-input --mode csv --compact '[1, 2, 1] | unique'
```

Expected stdout

```text
[1,2]
```

```sh
table --null-input --mode csv --compact '[1, 2, 3] | add'
```

Expected stdout

```text
6
```

```sh
table --null-input --mode csv --compact '"abc" | reverse'
```

Expected stdout

```text
"cba"
```

A filter with no match emits nothing and succeeds:

```sh
printf 'name,age\nAlice,30\nBob,20\n' | table --mode csv --compact '.[] | select(.age == "99")'
```

Expected stdout is empty. Exit status is `0`.

## Ordering and equality

Comparison and sorting use this kind order, lowest first:

1. null
2. boolean (`false` before `true`)
3. number
4. string (UTF-8 byte order)
5. array (lexicographic, then shorter first)
6. object (sorted key/value pairs, then entry count)

`==` and `!=` are structural equality under this order. `<`, `<=`, `>`, and
`>=` use the same order.

```sh
table --null-input --mode csv --compact '[null < false, false < 0, 0 < "", "" < [], [] < {}]'
```

Expected stdout

```text
[true,true,true,true,true]
```

## Cell semantics

- CSV and TSV cells enter the query as strings.
- Path traversal never converts a cell's type.
- `tonumber` is the only string-to-number conversion in version 1.
- `tostring` is the explicit value-to-text conversion.
- CSV and TSV output accepts string cells only. Convert non-string values first.

## Limits and errors

The query shares the command's finite limits. Defaults are 1 MiB of query
text, 4096 AST nodes, depth 128, 4,194,304 results, 10,000,000 work units, and
64 MiB of string bytes. `--limit` overrides the work limit with a positive
integer. The [command reference](table-cli.md#limits) lists them all.

| Error text | Exit status |
|---|---:|
| `table: query: ... at byte B (line L, column C)` | `4` |
| `table: evaluation: ...` | `5` |
| `table: limit: ...` | `5` |
| `table: conversion: ...` | `6` |

Evaluation and conversion errors tied to an expression also carry
`at byte B (line L, column C)`.

A parse error includes its position in the query text:

```sh
table --null-input --mode csv --compact 'if true then 1 else 2 end'
```

Exit status `4`, stderr

```text
table: query: unknown identifier at byte 0 (line 1, column 1)
```

An incompatible path step is an evaluation error:

```sh
printf 'name\nAlice\n' | table --mode csv --compact '.[0] | .[0]'
```

Exit status `5`, stderr

```text
table: evaluation: array index applied to non-array at byte 7 (line 1, column 8)
```

A failing conversion exits with status `6`:

```sh
table --null-input --mode csv --compact '"abc" | tonumber'
```

Exit status `6`, stderr

```text
table: conversion: string is not a finite number at byte 8 (line 1, column 9)
```

## Unsupported jq and yq syntax

The following table is notation, not runnable examples. Every entry is outside
version 1: unsupported query syntax is a query error, and unsupported input
formats are rejected by the command.

| Category | Not supported |
|---|---|
| Variables and binding | `$x`, `as $x`, `reduce`, `foreach` |
| Control flow | `if ... then ... else ... end`, `try ... catch`, `?`, `//`, `and`, `or`, `not` |
| Assignment and update | `=`, `|=`, `+=`, `-=`, `*=`, `/=`, `del` |
| Arithmetic | Binary `-`, `*`, `/`, `%` |
| Recursion | `..` |
| Functions and modules | `def`, `import`, `include` |
| Regular expressions | `test`, `match`, `capture`, `sub`, `gsub` |
| String interpolation | `"\(.name)"` |
| Format filters | `@csv`, `@tsv`, `@json`, `@base64` |
| Other builtins | `to_entries`, `from_entries`, `with_entries`, `group_by`, `min`, `max`, `flatten`, `range`, `split`, `join`, `contains`, `startswith`, `endswith`, `ltrimstr`, `rtrimstr`, `tojson`, `fromjson`, `first`, `last`, `nth`, `limit`, `paths`, `getpath`, `setpath` |
| Environment | `env`, `$ENV`, `input_filename`, `input_line_number` |
| Comments | `# comment` |
| Path chaining | `.a.b` (use `.a \| .b`) |
| Chained comparison | `1 < 2 < 3` |
| yq formats and operators | YAML, XML, TOML, and properties input; style and comment operators; front-matter handling |

The command reads CSV and TSV only. Use `--sort-keys` for JSON key ordering;
it is a command option, not a query operator.
